// Issue #100: the commands of `micchain <command>`. The ports have random names: no test may reach a MicChain the user runs.
#include <algorithm>
#include <atomic>
#include <thread>
#include <cstdlib>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "ContentFixture.h"
#include "FileSizeLimit.h"
#include "PumpUntil.h"
#include "app/Cli.h"
#include "nodes/ParamUnits.h"
#include "persistence/AutoSaver.h"
#include "persistence/SettingsStore.h"
#include "platform/CommandPort.h"

using namespace micchain;
using namespace micchain::test;
using juce::String;
using juce::StringArray;

namespace
{
struct CliRig : ContentRig
{
    MainWindow::Content& w { build() };
    bool login = false, approval = false;
    int loginChanges = 0;
    String loginProblem;
    int alerts = 0;
    HeaderBar::Model model;
    SettingsStore settings { dir };
    int muteChanges = 0;
    CliRig()
    {
        w.showError = [this](const String&) { ++alerts; };
        w.header.pollModel = [this] { w.setModel(model); return model; };
        w.header.onMutedChanged = [this](bool on) // as setMuted() in Main.cpp
        {
            ++muteChanges;
            model.muted = on;
            settings.setMuted(on);
            w.header.refresh();
        };
        model.status = "Running: mic -> BlackHole 2ch";
    }
    ~CliRig() { CHECK(alerts == 0); } // a problem is printed, never shown
    void save(const String& name, const StringArray& nodes)
    {
        c.loadEntries({});
        for (auto& n : nodes) c.insert(c.size(), n);
        REQUIRE(store.savePreset(name, toValueTree(c)));
    }
    CliReply run(const StringArray& args, const juce::MemoryBlock& input = {})
    {
        return runCommand(args, input, w, { [this] { return login; }, [this](bool on) { ++loginChanges; if (loginProblem.isEmpty()) login = on; return loginProblem; },
                                      [this] { return login && approval; },
                                      [this] { return settings.problem(); } });
    }
    void check(const StringArray& args, int code, const String& text)
    {
        CAPTURE(args.joinIntoString(" "));
        const auto reply = run(args);
        CHECK(reply.code == code);
        CHECK(reply.text == text);
    }
};

struct Printed { int code = -1; String out, err; double seconds = 0; };
String contents(FILE* f)
{
    std::rewind(f);
    juce::MemoryOutputStream all;
    char buffer[4096];
    while (const auto n = std::fread(buffer, 1, sizeof(buffer), f)) all.write(buffer, n);
    std::fclose(f);
    return all.toUTF8();
}
// The command as its own process would run it: on a second thread, while the message loop runs here (unless `!pump`).
Printed command(const StringArray& args, const String& port, double timeout = 5, bool pump = true, FILE* in = stdin)
{
    Printed p;
    auto *out = std::tmpfile(), *err = std::tmpfile();
    std::atomic<bool> done { false };
    std::thread t([&]
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        p.code = commandMain(args, in, out, err, port, timeout);
        p.seconds = (juce::Time::getMillisecondCounterHiRes() - start) / 1000.0;
        done = true;
    });
    if (pump) pumpUntil([&] { return done.load(); });
    t.join();
    p.out = contents(out);
    p.err = contents(err);
    return p;
}
// The same in a process of its own. Needed for two commands at a time: within one process, senders share one connection.
struct Process
{
    juce::ChildProcess child;
    String output;
    std::atomic<bool> done { false };
    std::thread reader; // JUCE returns no output once it has seen that the process ended
    Process(const StringArray& args, const String& port, double timeout = 5)
    {
        StringArray line { juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName(), "--command", port, String(timeout) };
        line.addArray(args);
        REQUIRE(child.start(line));
        reader = std::thread([this] { output = child.readAllProcessOutput(); done = true; });
    }
    ~Process() { if (reader.joinable()) reader.join(); }
    int exitCode() // waits, without the message loop
    {
        if (reader.joinable()) reader.join();
        return child.waitForProcessToFinish(5000) ? (int) child.getExitCode() : -1;
    }
};
String randomName() { return "micchain.tests." + juce::Uuid().toString(); }
double inTime() { return juce::Time::getMillisecondCounterHiRes() + 60000; }

// What answerCommand() hands to `run`; `ran` stays false if it refuses.
struct Received { bool ran = false; StringArray args; juce::MemoryBlock input, reply; };
Received receive(const juce::MemoryBlock& request, bool busy = false)
{
    Received r;
    r.reply = answerCommand(request, busy, [&](const StringArray& a, const juce::MemoryBlock& input) { r.ran = true; r.args = a; r.input = input; return CliReply { 0, "done" }; });
    return r;
}
juce::MemoryBlock bytesOf(const String& text) { return { text.toRawUTF8(), text.getNumBytesAsUTF8() }; }
// An app on its own port that answers with `f`.
struct Served
{
    String name = randomName();
    platform::CommandPort port;
    explicit Served(CliRig& f) : port(name, maxRequestBytes, [&f](juce::MemoryBlock r)
    {
        return answerCommand(std::move(r), f.rig.e.isBusy(), [&f](const StringArray& a, const juce::MemoryBlock& input) { return f.run(a, input); });
    }) {}
};
int codeOf(const juce::MemoryBlock& reply) { return juce::MemoryInputStream(reply, false).readInt(); }
}

TEST_CASE("cli: preset lists and selects", "[cli]")
{
    CliRig f;
    f.check({ "preset" }, 0, "");
    f.check({ "preset", "select", "Voice" }, 1, "There is no preset \"Voice\". There are no presets yet.");
    f.save("Voice", { "gate", "eq" });
    f.save("My calls", { "gain" });
    f.check({ "preset" }, 0, "-\tMy calls\n-\tVoice");

    f.check({ "preset", "select", "Voice" }, 0, "");
    CHECK(f.c.size() == 2);
    CHECK(f.w.current == "Voice");
    CHECK(f.w.canvas.tileForEntry(f.c.entryId(0)) != nullptr); // the window shows it
    f.check({ "preset" }, 0, "-\tMy calls\n*\tVoice");

    f.check({ "preset", "select", "Nothing" }, 1, "There is no preset \"Nothing\". The presets are: \"My calls\", \"Voice\".");
    f.check({ "preset", "select", "" }, 1, "There is no preset \"\". The presets are: \"My calls\", \"Voice\".");
    CHECK(f.w.current == "Voice");
    CHECK(f.c.size() == 2);

    if (f.store.listedName("MY CALLS").isNotEmpty()) // not on a case-sensitive volume
    {
        f.check({ "preset", "select", "MY CALLS" }, 0, "");
        CHECK(f.w.current == "My calls");
        f.check({ "preset" }, 0, "*\tMy calls\n-\tVoice");
    }
}

TEST_CASE("cli: a preset that cannot be loaded, or not whole, gives 1 and the problem", "[cli]")
{
    CliRig f;
    f.save("Voice", { "gate", "eq" });
    f.check({ "preset", "select", "Voice" }, 0, "");
    REQUIRE(f.store.presetsDir().getChildFile("Damaged.xml").replaceWithText("<MicChain version=\"1\"><Chain> x"));
    const auto damaged = f.run({ "preset", "select", "Damaged" });
    CHECK(damaged.code == 1);
    CHECK(damaged.text.startsWith("Could not open the preset \"Damaged\"."));
    CHECK(f.w.current == "Voice");
    CHECK(f.c.size() == 2);

    const auto text = f.store.presetsDir().getChildFile("Voice.xml").loadFileAsString();
    REQUIRE(f.store.presetsDir().getChildFile("Newer.xml").replaceWithText(text.replace("typeId=\"eq\"", "typeId=\"future\"")));
    const auto newer = f.run({ "preset", "select", "Newer" });
    CHECK(newer.code == 1);
    CHECK(newer.text.contains("\"future\""));
    CHECK(f.w.current == "Newer"); // loaded without the node, as in the window
    CHECK(f.c.size() == 1);
}

TEST_CASE("cli: selecting a preset opens no plugin window", "[cli]")
{
    CliRig f;
    const auto plugin = f.addPlugin("Example EQ", "Maker");
    f.save("Voice", { plugin, "gate" });
    f.w.select(f.c.entryId(1));
    const int windows = juce::Desktop::getInstance().getNumComponents();
    f.check({ "preset", "select", "Voice" }, 0, "");
    CHECK(f.c.size() == 2);
    CHECK(juce::Desktop::getInstance().getNumComponents() == windows);
}

TEST_CASE("cli: login and latency", "[cli]")
{
    CliRig f;
    f.check({ "login" }, 0, "off");
    f.check({ "login", "on" }, 0, "");
    CHECK(f.login);
    f.check({ "login" }, 0, "on");
    f.loginProblem = "macOS refused.";
    f.check({ "login", "off" }, 1, "macOS refused.");
    CHECK(f.login);

    f.model.latency.inputDeviceLatency = 200;
    f.check({ "latency" }, 0, formatLatency(f.model.latency).text);
    f.model.status = "Auto: running (used by Example)";
    f.model.latency.nodeLatencySamples = 480; // read when asked, not what the window showed last
    f.check({ "latency" }, 0, formatLatency(f.model.latency).text);
    for (auto* status : { "Stopped (mic released)", "Auto: waiting for an app to use BlackHole", "Error: no microphone" })
    {
        f.model.status = status; // the model keeps the last latency
        f.check({ "latency" }, 1, "There is no latency to show, because the audio is not running: " + String(status));
    }
}

TEST_CASE("cli: login says so while macOS still waits for the user's approval", "[cli]")
{
    const String waiting = "MicChain is a login item, but macOS does not start it at login before you allow it in System Settings > General > Login Items.";
    CliRig f;
    f.approval = true;
    f.check({ "login" }, 0, "off");
    f.check({ "login", "on" }, 1, waiting);
    CHECK(f.login);
    f.check({ "login" }, 1, waiting);
    f.check({ "login", "on" }, 1, waiting); // still, though nothing is left to change
    CHECK(f.loginChanges == 1);
    f.approval = false; // allowed
    f.check({ "login" }, 0, "on");
    f.check({ "login", "on" }, 0, "");
    CHECK(f.loginChanges == 1); // it was on already
    f.approval = true;
    f.check({ "login", "off" }, 0, "");
    CHECK_FALSE(f.login);
}

TEST_CASE("cli: mute shows and changes the state, and the window and the settings follow", "[cli]")
{
    CliRig f;
    f.check({ "mute" }, 0, "off");
    f.check({ "mute", "on" }, 0, "");
    CHECK(f.w.header.currentModel().muted);
    CHECK(f.w.muteToggle.getToggleState());
    CHECK(f.settings.muted());
    f.check({ "mute" }, 0, "on");
    f.check({ "mute", "on" }, 0, "");
    CHECK(f.muteChanges == 1); // it was muted already
    CHECK(f.w.header.currentModel().muted);

    f.check({ "mute", "off" }, 0, "");
    CHECK_FALSE(f.w.header.currentModel().muted);
    CHECK_FALSE(f.w.muteToggle.getToggleState());
    CHECK_FALSE(f.settings.muted());
    f.check({ "mute" }, 0, "off");

    f.model.muted = true; // muted with the shortcut, and the window has not polled yet
    f.check({ "mute" }, 0, "on");
    f.check({ "mute", "off" }, 0, "");
    CHECK_FALSE(f.model.muted);

    const int changes = f.muteChanges;
    for (auto& args : { StringArray { "mute", "maybe" }, StringArray { "mute", "" }, StringArray { "mute", "on", "off" } }) CHECK(f.run(args).code == 2);
    CHECK(f.muteChanges == changes);
}

TEST_CASE("cli: mute applies but gives 1 if it cannot be saved", "[cli]")
{
    const bool on = GENERATE(true, false);
    const String word = on ? "on" : "off";
    CliRig f;
    REQUIRE(f.settings.setMuted(!on));
    f.model.muted = !on;
    ::chmod(f.dir.getFullPathName().toRawUTF8(), 0555);
    const String problem = on ? "The microphone is muted now. Mute is not being saved: MicChain may start unmuted next time."
                              : "The microphone is not muted now. Unmute is not being saved: MicChain may start muted next time.";
    f.check({ "mute", word }, 1, problem);
    CHECK(f.w.header.currentModel().muted == on);
    CHECK(f.w.muteToggle.getToggleState() == on);
    f.check({ "mute" }, 0, word);
    f.check({ "mute", word }, 1, problem); // nothing left to change, but it is still not saved
    CHECK(f.muteChanges == 1);
    ::chmod(f.dir.getFullPathName().toRawUTF8(), 0755);
    f.settings.retry(); // as the app does with every poll
    f.check({ "mute", word }, 0, "");
    CHECK(f.settings.muted() == on);
}

TEST_CASE("cli: commands leave no gap in the audio", "[cli]")
{
    CliRig f;
    f.save("One", { "gain" });
    f.save("Two", { "gain", "gain" });
    const auto name = randomName();
    platform::CommandPort port(name, maxRequestBytes, [&](const juce::MemoryBlock& r)
    {
        return answerCommand(r, false, [&](const StringArray& a, const juce::MemoryBlock& input) { return f.run(a, input); });
    });
    f.rig.blocks(100); // past the first fades
    std::atomic<bool> stop { false };
    float lowest = 1, highest = 1;
    std::thread audio([&]
    {
        while (!stop)
        {
            f.rig.block();
            const auto [low, high] = std::minmax_element(f.rig.out1.begin(), f.rig.out1.end());
            lowest = std::min(lowest, *low);
            highest = std::max(highest, *high);
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    });
    for (int i = 0; i < 5; ++i)
        for (auto& args : { StringArray { "preset", "select", "One" }, StringArray { "latency" }, StringArray { "preset", "select", "Two" }, StringArray { "preset" } })
            CHECK(command(args, name).code == 0);
    stop = true;
    audio.join();
    CHECK(lowest > 0.99f); // both presets pass the signal, which is 1, through unchanged
    CHECK(highest < 1.01f);
}

TEST_CASE("cli: a preset can be selected by its name as it is listed", "[cli]")
{
    CliRig f;
    const auto hidden = [](const String& a, int c, const String& b) { return a + String::charToString((juce::juce_wchar) c) + b; };
    f.save(hidden("Vo", 0xad, "ice"), { "gate" }); // a soft hyphen
    f.save("Calls", { "gain", "eq" });
    f.save(hidden("Ca", 0x200b, "lls"), { "gain" });
    f.save(hidden("Tw", 0x200b, "in"), { "gain" });
    f.save(hidden("Twi", 0x200b, "n"), { "gain" });

    f.check({ "preset", "select", "Voice" }, 0, "");
    CHECK(f.w.current == hidden("Vo", 0xad, "ice"));
    CHECK(f.run({ "preset" }).text.contains("*\tVoice"));
    f.check({ "preset", "select", "Calls" }, 0, ""); // the exact name comes first
    CHECK(f.w.current == "Calls");
    CHECK(f.c.size() == 2);
    f.check({ "preset", "select", "Twin" }, 1, "More than one preset is shown as \"Twin\". Select it in the window.");
    CHECK(f.w.current == "Calls");
}

TEST_CASE("cli: an empty preset name selects nothing", "[cli]") // an unset variable in a script
{
    CliRig f;
    f.save("Voice", { "gate" });
    f.save(String::charToString(0x200b), { "gain", "eq" }); // is listed without a name
    f.check({ "preset", "select", "Voice" }, 0, "");
    CHECK(f.run({ "preset", "select", "" }).code == 1);
    CHECK(f.w.current == "Voice");
    CHECK(f.c.size() == 1);
}

TEST_CASE("cli: a huge preset name is refused at once", "[cli]")
{
    CliRig f;
    f.save("Voice", { "gate" });
    const auto start = juce::Time::getMillisecondCounter();
    const auto reply = f.run({ "preset", "select", String::repeatedString("a", 300000) });
    CHECK(juce::Time::getMillisecondCounter() - start < 500);
    CHECK(reply.code == 1);
    CHECK(reply.text.length() < 400);
}

// A plugin can run a message loop while it is created or its editor is bound again, and a command arrives in there.
TEST_CASE("cli: a command during a chain change is refused and does not disturb it", "[cli]")
{
    CliRig f;
    std::function<void()> inside;
    const auto d = desc("Slow", "Maker");
    f.r.registerNode(typeOf(d), "Slow", [&]
    {
        if (inside) std::exchange(inside, nullptr)();
        return std::make_unique<PluginNode>(std::make_unique<Fake>("Slow"), d);
    });
    f.save("A", { "gate" });
    f.save("B", { typeOf(d), "eq", "gain" });
    f.save("Start", { "limiter", "gain" });
    f.check({ "preset", "select", "Start" }, 0, "");
    int code = -1;
    const auto command = [&]
    {
        code = codeOf(answerCommand(commandRequest({ "preset", "select", "A" }, inTime()), f.rig.e.isBusy(), [&](const StringArray& a, const juce::MemoryBlock& input) { return f.run(a, input); }));
    };
    CHECK_FALSE(f.rig.e.isBusy());

    SECTION("while a preset loads in the window")
    {
        inside = command;
        CHECK(f.w.loadPreset("B").isEmpty());
        CHECK(f.w.current == "B");
        CHECK(f.c.size() == 3);
    }
    SECTION("while the window follows the loaded preset")
    {
        struct Listener : juce::ChangeListener
        {
            std::function<void()> action;
            void changeListenerCallback(juce::ChangeBroadcaster*) override { if (action) std::exchange(action, nullptr)(); }
        } listener;
        listener.action = command;
        f.c.addChangeListener(&listener);
        CHECK(f.w.loadPreset("B").isEmpty());
        f.c.removeChangeListener(&listener);
        CHECK(f.w.current == "B");
        CHECK(f.c.size() == 3);
    }
    SECTION("while a plugin is added")
    {
        inside = command;
        f.w.appendNode(typeOf(d));
        CHECK(f.w.current == "Start");
        CHECK(f.c.size() == 3);
    }
    CHECK(code == 1);
    CHECK_FALSE(f.rig.e.isBusy());
    command();
    CHECK(code == 0);
    CHECK(f.w.current == "A");
}

TEST_CASE("cli: a preset that the window refuses is an error without an alert", "[cli]")
{
    CliRig f;
    f.r.registerNode("test.slow", "Slow", [&]
    {
        f.check({ "preset", "select", "A" }, 1, "MicChain is still changing the chain, so the preset \"A\" was not loaded. Try again when the change is done.");
        return std::make_unique<PluginNode>(std::make_unique<Fake>("Slow"), desc("Slow", "Maker"));
    });
    f.save("A", { "gate" });
    f.w.current = "A";
    f.w.appendNode("test.slow");
    CHECK(f.alerts == 0);
    CHECK(f.c.size() == 2);
    CHECK(f.w.current == "A");
}

TEST_CASE("cli: mute works while the chain is busy", "[cli]") // as the shortcut does: a plugin can keep a dialog open in there
{
    struct Slow : Fake
    {
        std::function<void()>& inside;
        explicit Slow(std::function<void()>& f) : Fake("Slow"), inside(f) {}
        void prepareToPlay(double, int) override { if (inside) std::exchange(inside, nullptr)(); }
    };
    CliRig f;
    std::function<void()> whenCreated, whenPrepared;
    const auto d = desc("Slow", "Maker");
    f.r.registerNode(typeOf(d), "Slow", [&]
    {
        if (whenCreated) std::exchange(whenCreated, nullptr)();
        return std::make_unique<PluginNode>(std::make_unique<Slow>(whenPrepared), d);
    });
    f.c.insert(0, "gain");
    f.w.header.pollModel = [&] // as Main.cpp: reads the engine and the live nodes
    {
        f.model.muted = f.rig.e.isMuted();
        f.model.latency.nodeLatencySamples = f.c.totalLatencySamples();
        f.w.setModel(f.model);
        return f.model;
    };
    f.w.header.onMutedChanged = [&](bool on) { f.rig.e.setMuted(on); f.settings.setMuted(on); f.w.header.refresh(); };
    f.rig.blocks(100);
    REQUIRE(f.rig.out1.back() > 0.9f);

    int runs = 0;
    const auto mute = [&]
    {
        ++runs;
        CHECK(f.rig.e.isBusy());
        const auto ask = [&](const StringArray& args) { return codeOf(answerCommand(commandRequest(args, inTime()), f.rig.e.isBusy(), [&](const StringArray& a, const juce::MemoryBlock& input) { return f.run(a, input); })); };
        CHECK(ask({ "mute", "on" }) == 0);
        CHECK(ask({ "mute" }) == 0);
        CHECK(ask({ "latency" }) == 1); // still refused, like every other command
        CHECK(ask({}) == 1);
    };
    SECTION("while a plugin is created") { whenCreated = mute; f.w.appendNode(typeOf(d)); }
    SECTION("while the new chain is prepared") { whenPrepared = mute; f.w.appendNode(typeOf(d)); }
    SECTION("while the audio starts")
    {
        f.w.appendNode(typeOf(d));
        whenPrepared = mute;
        f.rig.e.prepare(kSr, kBlock);
    }
    CHECK(runs == 1);
    CHECK(f.c.size() == 2);
    CHECK(f.w.muteToggle.getToggleState());
    CHECK(f.settings.muted());
    f.rig.blocks(100);
    CHECK(f.rig.out1.back() == 0.f);
}

TEST_CASE("cli: names are printed without control characters", "[cli]")
{
    CliRig f;
    f.save("Voice", { "gate" });
    const auto file = f.store.presetsDir().getChildFile("Voice.xml");
    REQUIRE(file.copyFileTo(file.getSiblingFile("A\t\x1b[31mB\nC.xml")));
    REQUIRE(file.moveFileTo(file.getSiblingFile("Vo" + String::charToString(0x202e) + "ice.xml"))); // reverses what follows
    f.check({ "preset" }, 0, "-\tA [31mB C\n-\tVoice");
    const auto unknown = f.run({ "preset", "select", "\x1b[2J" });
    CHECK(unknown.code == 1);
    CHECK_FALSE(unknown.text.containsChar(0x1b));
    CHECK_FALSE(unknown.text.containsChar(0x202e));

    REQUIRE(f.store.presetsDir().getChildFile("Da" + String::charToString(0x202e) + "maged.xml").replaceWithText("x"));
    const auto damaged = f.run({ "preset", "select", "Da" + String::charToString(0x202e) + "maged" });
    CHECK(damaged.text.startsWith("Could not open the preset \"Damaged\"."));

    f.model.status = "Error: \x1b[31mno device";
    CHECK_FALSE(f.run({ "latency" }).text.containsChar(0x1b));
}

TEST_CASE("cli: wrong usage gives 2 and the help text", "[cli]")
{
    CliRig f;
    f.save("Voice", { "gate" });
    const auto help = command({ "help" }, randomName()); // no app is running
    CHECK(help.code == 0);
    CHECK(help.err.isEmpty());
    CHECK(help.out.startsWith("MicChain " + appVersionLabel() + "\n"));
    for (auto* line : { "micchain preset ", "micchain preset select NAME ", "micchain preset export NAME > FILE ", "micchain preset import [NAME] < FILE ",
                         "micchain input [NAME|UID|default] ", "micchain output [NAME|UID] ", "micchain node ", "micchain node N on|off ", "micchain node N [SETTING VALUE] ", "micchain latency ", "micchain login [on|off] ", "micchain mute [on|off] ", "micchain help " })
        CHECK(help.out.contains(line));
    CHECK(command({ "--help" }, randomName()).out == help.out);
    CHECK(command({ "-h" }, randomName()).out == help.out);
    const auto version = command({ "--version" }, randomName());
    CHECK(version.code == 0);
    CHECK(version.out == "MicChain " + appVersionLabel() + "\n");

    for (auto& args : { StringArray { "nonsense" }, StringArray { "" }, StringArray { "help", "me" },
                        StringArray {}, StringArray { "--nonsense" }, StringArray { "-psn_0_1" }, StringArray { "-h", "x" }, StringArray { "--version", "x" } })
    {
        CAPTURE(args.joinIntoString(" "));
        const auto wrong = command(args, randomName());
        CHECK(wrong.code == 2);
        CHECK(wrong.out.isEmpty());
        CHECK(wrong.err == help.out);
    }
    for (auto& args : { StringArray { "preset", "Voice" }, StringArray { "preset", "select" }, StringArray { "preset", "select", "Voice", "x" },
                        StringArray { "latency", "now" }, StringArray { "login", "ON" }, StringArray { "login", "on", "off" }, StringArray { "mute", "ON" },
                        StringArray { "preset", "export" }, StringArray { "preset", "export", "Voice", "x" }, StringArray { "preset", "import", "a", "b" },
                        StringArray { "input", "a", "b" }, StringArray { "output", "a", "b" }, StringArray { "node", "1", "threshold" },
                        StringArray { "node", "1", "gain", "1", "2" }, StringArray { "nonsense" }, StringArray {} })
    {
        CAPTURE(args.joinIntoString(" "));
        const auto wrong = f.run(args);
        CHECK(wrong.code == 2);
        CHECK(wrong.text.trimEnd() == help.out.trimEnd());
    }
    CHECK_FALSE(f.login);
    CHECK(f.w.current.isEmpty());
}

TEST_CASE("cli: the app's own path starts the app, unless a command follows", "[cli]")
{
    for (auto* program : { "/Applications/MicChain.app/Contents/MacOS/MicChain", "./MicChain", "/tmp/micchain/MicChain", "/tmp/micchain.app/Contents/MacOS/MicChain", "" })
    {
        CAPTURE(program);
        CHECK_FALSE(isCommand(program, {}));
        CHECK_FALSE(isCommand(program, { "-psn_0_1" }));
        CHECK_FALSE(isCommand(program, { "-NSDocumentRevisionsDebugMode", "YES" }));
        CHECK(isCommand(program, { "--help" }));
        CHECK(isCommand(program, { "-h" }));
        CHECK(isCommand(program, { "--version" }));
        CHECK(isCommand(program, { "help" }));
        CHECK(isCommand(program, { "nonsense" }));
    }
}

TEST_CASE("cli: every call by the installed link or by a bare name is a command", "[cli]") // bare: found by a shell in PATH
{
    for (auto* program : { "micchain", "./micchain", "/usr/local/bin/micchain", "MicChain", "MICCHAIN", "mc" })
    {
        CAPTURE(program);
        for (auto& args : { StringArray {}, StringArray { "-h" }, StringArray { "--version" }, StringArray { "-psn_0_1" }, StringArray { "" }, StringArray { "preset" } })
            CHECK(isCommand(program, args));
    }
}

TEST_CASE("cli: request and reply survive encoding", "[cli]")
{
    const StringArray args { "preset", "", "two words", "\"quotes\" 'and' \\", String::fromUTF8("\xd0\x93\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81 \xf0\x9f\x8e\x99"), "line\nbreak", "" };
    const auto request = commandRequest(args, inTime());
    const auto got = receive(request);
    CHECK(got.ran);
    CHECK(got.args == args);
    CHECK(codeOf(got.reply) == 0);

    for (size_t length = 0; length < request.getSize(); ++length) // cut off anywhere
        if (const auto r = receive({ request.getData(), length }); r.ran || codeOf(r.reply) != 3) FAIL("ran, cut at " << length);
    auto more = request;
    more.append("x", 1);
    CHECK_FALSE(receive(more).ran);
    const juce::MemoryBlock input("a\0\xff\r\nb", 6); // not text
    const auto withInput = commandRequest({ "preset", "import" }, inTime(), appVersionLabel(), input);
    CHECK(receive(withInput).args == StringArray { "preset", "import" });
    CHECK((receive(withInput).input == input));
    for (size_t length = 0; length < withInput.getSize(); ++length)
        if (receive({ withInput.getData(), length }).ran) FAIL("ran, cut at " << length);
    CHECK_FALSE(receive(commandRequest({ "preset", String::repeatedString("a", (int) maxArgumentBytes) }, inTime())).ran);
    for (size_t i = 0; i < request.getSize(); ++i) // damaged anywhere: must not crash or read past the end
        for (const char value : { '\x7f', '\x80', '\xff' })
        {
            juce::MemoryBlock damaged(request);
            damaged[i] = value;
            receive(damaged);
        }

    const auto name = randomName();
    const String answer = String::fromUTF8("\xd0\x93\xd0\xbe\xd0\xbb\xd0\xbe\xd1\x81\n\"two\"");
    platform::CommandPort port(name, maxRequestBytes, [&](const juce::MemoryBlock& r)
    {
        return answerCommand(r, false, [&](const StringArray& a, const juce::MemoryBlock&) { CHECK(a == args); return CliReply { 0, answer }; });
    });
    const auto p = command(args, name);
    CHECK(p.code == 0);
    CHECK(p.out == answer + "\n");
    CHECK(p.err.isEmpty());
}

TEST_CASE("cli: a damaged reply gives 3", "[cli]")
{
    const auto name = randomName();
    juce::MemoryBlock reply;
    platform::CommandPort port(name, maxRequestBytes, [&](const juce::MemoryBlock&) { return reply; });
    for (auto& [data, size] : { std::pair<const char*, size_t> { "\0\0\0", 3 }, { "\x04\0\0\0text", 8 }, { "\xff\xff\xff\xfftext", 8 }, { "\0\0\0\0\xc3", 5 } })
    {
        CAPTURE(size);
        reply = { data, size };
        const auto p = command({ "latency" }, name);
        CHECK(p.code == 3);
        CHECK(p.out.isEmpty());
        CHECK(p.err == "MicChain sent an answer that this command cannot read. Quit and reopen MicChain.\n");
    }
}

TEST_CASE("cli: an answer is printed without what could control the terminal", "[cli]") // another program may hold the port's name
{
    const auto name = randomName();
    CliReply reply;
    platform::CommandPort port(name, maxRequestBytes, [&](const juce::MemoryBlock& r) { return answerCommand(r, false, [&](const StringArray&, const juce::MemoryBlock&) { return reply; }); });
    const auto raw = "*\t\x1b]0;x\x07" + String::charToString(0x202e) + "A\n\n  b\t\tc\t\n";
    reply = { 0, raw };
    CHECK(command({ "preset" }, name).out == "*\t]0;xA\n\n  b\t\tc\t\n");
    reply = { 1, raw };
    CHECK(command({ "preset" }, name).err == "*\t]0;xA\n\n  b\t\tc\t\n");
}

TEST_CASE("cli: another version, a late request and a request during another one do not run", "[cli]")
{
    const auto text = [](const juce::MemoryBlock& reply) { return String::fromUTF8((const char*) reply.getData() + 4, (int) reply.getSize() - 4); };
    const auto other = receive(commandRequest({ "preset" }, inTime(), "v0.0.1"));
    CHECK_FALSE(other.ran);
    CHECK(codeOf(other.reply) == 3);
    CHECK(text(other.reply) == "MicChain " + appVersionLabel() + " is running, but this command is from v0.0.1. Quit and reopen MicChain.");

    for (const double deadline : { juce::Time::getMillisecondCounterHiRes() - 1, 0.0, std::numeric_limits<double>::quiet_NaN() })
    {
        const auto late = receive(commandRequest({ "preset" }, deadline));
        CHECK_FALSE(late.ran);
        CHECK(codeOf(late.reply) == 3);
    }
    const auto busy = receive(commandRequest({ "preset" }, inTime()), true);
    CHECK_FALSE(busy.ran);
    CHECK(codeOf(busy.reply) == 1);

    // a plugin runs a message loop inside the first command, and a second one arrives there
    CliRig f;
    const auto name = randomName();
    std::unique_ptr<Process> second;
    int runs = 0;
    platform::CommandPort port(name, maxRequestBytes, [&](const juce::MemoryBlock& r)
    {
        return answerCommand(r, false, [&](const StringArray& a, const juce::MemoryBlock&)
        {
            if (++runs == 1)
            {
                second = std::make_unique<Process>(StringArray { "login", "on" }, name);
                CHECK(pumpUntil([&] { return second->done.load(); })); // refused while the first one still runs
            }
            return f.run(a);
        });
    });
    const auto first = command({ "login" }, name);
    CHECK(runs == 1);
    REQUIRE(second != nullptr);
    CHECK(second->exitCode() == 1);
    CHECK(second->output.endsWith("MicChain is busy with another command, a change of the chain or the start of the audio. Nothing was changed. Try again.\n")); // JUCE's Debug build prints its version first
    CHECK_FALSE(f.login);
    CHECK(first.code == 0);
    CHECK(first.out == "off\n");
    CHECK(command({ "login", "on" }, name).code == 0); // free again
    CHECK(f.login);
}

// The app's window and the mute shortcut wait while a request is looked at, so one that is refused must cost next to nothing.
TEST_CASE("cli: the largest unusable requests are refused at once", "[cli]")
{
    const auto text = [](const juce::MemoryBlock& reply) { return String::fromUTF8((const char*) reply.getData() + 4, (int) reply.getSize() - 4); };
    const auto invisible = [](size_t size) { juce::MemoryBlock b(size); b.fillWith(1); return String::fromUTF8((const char*) b.getData(), (int) size); };
    CHECK(text(receive(commandRequest({ "preset" }, inTime(), "v" + String::repeatedString("1", 99))).reply).contains("Quit and reopen"));
    CliRig f;
    f.save("Voice", { "gate" });
    const auto most = maxRequestBytes - 200;
    const juce::MemoryBlock input(most, true);
    juce::MemoryOutputStream endless; // two billion arguments, all empty
    endless.writeInt((int) appVersionLabel().getNumBytesAsUTF8());
    endless << appVersionLabel();
    endless.writeDouble(inTime());
    endless.writeInt(std::numeric_limits<int>::max());
    endless << input;
    struct Case { const char* what; juce::MemoryBlock request; int code; };
    for (auto& [what, request, code] : { Case { "version", commandRequest({ "preset" }, inTime(), invisible(most)), 3 },
                                         Case { "version over 100 bytes", commandRequest({ "preset" }, inTime(), String::repeatedString("1", 101)), 3 },
                                         Case { "argument", commandRequest({ "preset", "select", invisible(most) }, inTime()), 3 },
                                         Case { "number of arguments", endless.getMemoryBlock(), 3 },
                                         Case { "input for another command", commandRequest({ "mute" }, inTime(), appVersionLabel(), input), 3 },
                                         Case { "input for another preset command", commandRequest({ "preset", "export", "Voice" }, inTime(), appVersionLabel(), input), 3 },
                                         Case { "preset name", commandRequest({ "preset", "select", invisible(1900000) }, inTime()), 1 },
                                         Case { "import name", commandRequest({ "preset", "import", invisible(1900000) }, inTime(), appVersionLabel(), bytesOf(f.run({ "preset", "export", "Voice" }).text)), 1 },
                                         Case { "device name", commandRequest({ "input", invisible(1900000) }, inTime()), 1 },
                                         Case { "node number", commandRequest({ "node", invisible(1900000) }, inTime()), 1 },
                                         Case { "node value", commandRequest({ "node", "1", "threshold", invisible(1900000) }, inTime()), 1 } })
    {
        CAPTURE(what);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        const auto reply = answerCommand(request, false, [&](const StringArray& a, const juce::MemoryBlock& i) { return f.run(a, i); });
        CHECK(juce::Time::getMillisecondCounterHiRes() - start < 1000);
        CHECK(codeOf(reply) == code);
        CHECK(reply.getSize() < 1000);
        if (code == 3) CHECK(text(reply) == "MicChain could not read the request.");
    }
}

TEST_CASE("cli: waiting for a busy app does not fill standard error", "[cli]")
{
    CliRig f;
    Served app(f);
    std::vector<std::unique_ptr<Process>> processes; // more than the system queues for one port. It logs every step of the waiting
    for (int i = 0; i < 10; ++i) processes.push_back(std::make_unique<Process>(StringArray { "mute" }, app.name, 8.0));
    juce::Thread::sleep(2500); // as during a large export
    for (auto& p : processes)
    {
        CHECK(pumpUntil([&] { return p->done.load(); }));
        CHECK(p->exitCode() == 0);
        CHECK(p->output.contains("off\n"));
        CHECK(StringArray::fromLines(p->output).size() <= 7); // JUCE's own line, the result, the end, and up to four of the log
    }
}

TEST_CASE("cli: no app and no answer give 3 with different messages", "[cli]")
{
    const auto name = randomName();
    const auto none = command({ "preset" }, name);
    CHECK(none.code == 3);
    CHECK(none.err == "MicChain is not running, or it is still starting.\n");
    CHECK(none.seconds < 1);

    int runs = 0;
    platform::CommandPort port(name, maxRequestBytes, [&](const juce::MemoryBlock& r)
    {
        return answerCommand(r, false, [&](const StringArray&, const juce::MemoryBlock&) { ++runs; return CliReply(); });
    });
    const auto hung = command({ "login", "on" }, name, 0.3, false);
    CHECK(hung.code == 3);
    CHECK(hung.out.isEmpty());
    CHECK(hung.err == "MicChain did not answer. If it had already started the command, it may still finish it.\n");
    CHECK(hung.seconds < 2);
    CHECK(command({ "latency" }, name).code == 0); // the app is back ...
    CHECK(runs == 1);                              // ... and does not carry out the one that was given up
}

TEST_CASE("cli: many commands to a hung app all give up in time", "[cli]")
{
    const auto name = randomName();
    int runs = 0;
    platform::CommandPort port(name, maxRequestBytes, [&](const juce::MemoryBlock& r)
    {
        return answerCommand(r, false, [&](const StringArray&, const juce::MemoryBlock&) { ++runs; return CliReply(); });
    });
    std::vector<std::unique_ptr<Process>> processes; // more than the system queues for one port: then even sending has to wait
    for (int i = 0; i < 10; ++i) processes.push_back(std::make_unique<Process>(StringArray { "login", "on" }, name, 1.0));
    const auto start = juce::Time::getMillisecondCounter();
    for (auto& p : processes)
    {
        CHECK(p->exitCode() == 3);
        CHECK(p->output.contains("MicChain did not answer."));
    }
    CHECK(juce::Time::getMillisecondCounter() - start < 4000);
    CHECK(command({ "latency" }, name).code == 0);
    CHECK(runs == 1); // none of the ten
}

TEST_CASE("cli: output that cannot be written gives 1", "[cli]")
{
    auto *readOnly = std::fopen("/dev/null", "r"), *err = std::tmpfile();
    CHECK(commandMain({ "help" }, stdin, readOnly, err, randomName()) == 1);
    std::fclose(readOnly);
    CHECK(contents(err) == "Could not write the whole output.\n");

    auto *full = std::tmpfile(), *problem = std::tmpfile();
    const auto code = [&]
    {
        const FileSizeLimit limit(10); // a full disk: noticed only when the buffer is written out
        return commandMain({ "help" }, stdin, full, problem, randomName());
    }();
    CHECK(code == 1); // out here, where a failure can be written
    std::fclose(full);
    std::fclose(problem);
}

// ---- preset export and import

namespace
{
String xmlOf(const juce::ValueTree& t) { return t.isValid() ? t.createXml()->toString() : String(); }
juce::ValueTree pluginNode(const juce::PluginDescription& d, const juce::MemoryBlock& state)
{
    juce::ValueTree node("Node"), plugin("Plugin");
    node.setProperty("typeId", typeOf(d), nullptr);
    node.setProperty("bypassed", "1", nullptr);
    plugin.setProperty("description", d.createXml()->toString(), nullptr);
    plugin.setProperty("state", state.toBase64Encoding(), nullptr);
    node.addChild(plugin, -1, nullptr);
    return node;
}
// A file that is removed when it is closed.
FILE* fileWith(const juce::MemoryBlock& data)
{
    auto* f = std::tmpfile();
    REQUIRE(std::fwrite(data.getData(), 1, data.getSize(), f) == data.getSize());
    std::rewind(f);
    return f;
}
}

TEST_CASE("cli: preset exports and imports", "[cli]")
{
    CliRig f;
    f.save("Voice", { "gate", "eq", "gain" });
    auto tree = f.store.loadPreset("Voice");
    const auto installed = desc("Installed", "Maker"), missing = desc("Mi\x1b[31mssing", "Maker");
    f.known.addType(installed);
    tree.getChild(0).getChild(1).setProperty("bypassed", "1", nullptr);
    tree.getChild(0).addChild(pluginNode(installed, juce::MemoryBlock(100000, true)), 1, nullptr);
    tree.getChild(0).addChild(pluginNode(missing, bytesOf("settings")), 0, nullptr);
    REQUIRE(f.store.savePreset("Voice", tree));
    f.save("In use", { "limiter" });
    f.check({ "preset", "select", "In use" }, 0, "");

    const auto exported = f.run({ "preset", "export", "Voice" });
    CHECK(exported.code == 0);
    CHECK((exported.text == presetToJson("Voice", f.store.loadPreset("Voice"))));
    const auto file = bytesOf(exported.text);

    const auto rest = "\nNot installed or not scanned: \"Mi[31mssing\". Their settings are kept.";
    const auto same = f.run({ "preset", "import" }, file); // the name in the file is taken
    CHECK(same.code == 1);
    CHECK(same.text == "There is already a preset \"Voice\", and it was not changed. Give another name: micchain preset import NAME");
    const auto copy = f.run({ "preset", "import", "Copy" }, file);
    CHECK(copy.code == 0);
    CHECK(copy.text == "Copy" + String(rest));
    CHECK(xmlOf(f.store.loadPreset("Copy")) == xmlOf(f.store.loadPreset("Voice")));
    REQUIRE(f.store.deletePreset("Voice"));
    CHECK(f.run({ "preset", "import" }, file).text == "Voice" + String(rest));
    CHECK(xmlOf(f.store.loadPreset("Copy")) == xmlOf(f.store.loadPreset("Voice")));
    CHECK(f.run({ "preset", "import", " a/b " }, file).text == "a_b" + String(rest)); // the name it really has

    CHECK(f.w.current == "In use"); // nothing of all this touched the chain
    CHECK(f.c.size() == 1);
    CHECK(f.c.typeId(0) == "limiter");
}

TEST_CASE("cli: an import that is refused saves nothing", "[cli]")
{
    CliRig f;
    f.save("Voice", { "gate" });
    const auto json = f.run({ "preset", "export", "Voice" }).text;
    const auto good = bytesOf(json), noName = bytesOf(json.replace("\"Voice\"", "\"\""));
    REQUIRE(noName != good);
    const auto refused = [&](const StringArray& args, const juce::MemoryBlock& input, const String& why)
    {
        CAPTURE(args.joinIntoString(" ").substring(0, 100));
        const auto r = f.run(args, input);
        CHECK(r.code == 1);
        CHECK(r.text.contains(why));
        CHECK(r.text.length() < 500);
        CHECK(f.store.presetNames() == StringArray { "Voice" });
    };
    refused({ "preset", "import", "Voice" }, good, "already a preset \"Voice\"");
    if (f.store.listedName("VOICE").isNotEmpty()) refused({ "preset", "import", "VOICE" }, good, "already a preset \"Voice\"");
    refused({ "preset", "import" }, noName, "has no name");
    for (auto& name : { String(), String(".x"), String("~x"), String::repeatedString("a", 201), String::repeatedString("a", 300000) })
        refused({ "preset", "import", name }, good, "cannot be used");
    refused({ "preset", "import", "New" }, {}, "It is not a MicChain preset");
    refused({ "preset", "import", "New" }, bytesOf("<html>"), "It is not a MicChain preset");
    refused({ "preset", "import", "New" }, { good.getData(), good.getSize() - 5 }, "It is not a MicChain preset");
    refused({ "preset", "import", "New" }, bytesOf(json.replace("\"version\": 1", "\"version\": 2")), "newer version");
    refused({ "preset", "import", "New" }, juce::MemoryBlock(maxPresetFileBytes + 1, true), "larger than 64 MB");
    CHECK(f.run({ "preset", "import" }, { good.getData(), good.getSize() }).text.contains("already"));

    ::chmod(f.store.presetsDir().getFullPathName().toRawUTF8(), 0555);
    refused({ "preset", "import", "New" }, good, "Could not save the preset \"New\"");
    ::chmod(f.store.presetsDir().getFullPathName().toRawUTF8(), 0755);
}

TEST_CASE("cli: an export that is refused prints only the problem", "[cli]")
{
    CliRig f;
    f.save("Voice", { "gate" });
    CHECK(f.run({ "preset", "export", "Nothing" }).text == "There is no preset \"Nothing\". The presets are: \"Voice\".");
    f.save("Many", StringArray());
    auto tree = f.store.loadPreset("Voice");
    while (tree.getChild(0).getNumChildren() < 101) tree.getChild(0).addChild(tree.getChild(0).getChild(0).createCopy(), -1, nullptr);
    REQUIRE(f.store.savePreset("Many", tree));
    f.check({ "preset", "export", "Many" }, 1, "Could not export the preset. It has more than 100 nodes.");

    const auto text = f.store.presetsDir().getChildFile("Voice.xml").loadFileAsString();
    REQUIRE(f.store.presetsDir().getChildFile("Newer.xml").replaceWithText(text.replace("version=\"1\"", "version=\"2\"")));
    REQUIRE(f.store.presetsDir().getChildFile("Damaged.xml").replaceWithText("<MicChain version=\"1\"><Chain> x"));
    for (auto* name : { "Newer", "Damaged" })
    {
        const auto r = f.run({ "preset", "export", name });
        CHECK(r.code == 1);
        CHECK(r.text.startsWith("Could not open the preset " + String(name).quoted()));
    }
}

TEST_CASE("cli: an exported preset is printed byte for byte", "[cli]")
{
    CliRig f;
    const auto name = String::fromUTF8("\xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9  \xe2\x80\xae\xc2\x9b x\xe2\x80\x8d"); // joiners, direction and control characters
    f.save(name, { "gate", "eq" });
    const auto wanted = presetToJson(name, f.store.loadPreset(name));
    REQUIRE(wanted.contains(name));
    Served app(f);
    const auto p = command({ "preset", "export", name }, app.name);
    CHECK(p.code == 0);
    CHECK(p.err.isEmpty());
    CHECK((bytesOf(p.out) == bytesOf(wanted)));
    f.c.loadEntries({});
    const auto back = command({ "preset", "import", "Copy" }, app.name, 5, true, fileWith(bytesOf(p.out)));
    CHECK(back.code == 0);
    CHECK(back.out == "Copy\n");
    CHECK(xmlOf(f.store.loadPreset("Copy")) == xmlOf(f.store.loadPreset(name)));

    // a stranger that holds the port's name must not control the terminal with it
    const auto other = randomName();
    platform::CommandPort port(other, maxRequestBytes, [](const juce::MemoryBlock& r)
    {
        return answerCommand(r, false, [](const StringArray&, const juce::MemoryBlock&) { return CliReply { 0, "{\x1b[2J}\n" }; });
    });
    const auto strange = command({ "preset", "export", "x" }, other);
    CHECK(strange.code == 3);
    CHECK(strange.out.isEmpty());
}

TEST_CASE("cli: import reads a pipe that is slow, endless or never closed", "[cli]")
{
    CliRig f;
    f.save("Voice", { "gate" });
    const auto json = bytesOf(f.run({ "preset", "export", "Voice" }).text);
    Served app(f);
    int ends[2];
    REQUIRE(::pipe(ends) == 0);
    auto* in = ::fdopen(ends[0], "r");
    std::atomic<bool> stop { false };
    const auto feed = [&](std::function<bool()> writeOnce) { return std::thread([&, writeOnce] { while (!stop && writeOnce()) {} ::close(ends[1]); }); };
    const auto imported = [&](double timeout) { return command({ "preset", "import", "Copy" }, app.name, timeout, true, in); };

    SECTION("slow, in small pieces")
    {
        size_t at = 0;
        auto writer = feed([&]
        {
            const auto n = std::min((size_t) 700, json.getSize() - at);
            ::usleep(20000);
            if (n > 0) CHECK(::write(ends[1], static_cast<const char*>(json.getData()) + at, n) == (ssize_t) n);
            at += n;
            return n > 0;
        });
        const auto p = imported(5);
        writer.join();
        CHECK(p.code == 0);
        CHECK(p.out == "Copy\n");
    }
    SECTION("endless and fast: it stops reading at the limit")
    {
        std::signal(SIGPIPE, SIG_IGN);
        const std::vector<char> data(65536, ' ');
        auto writer = feed([&] { return ::write(ends[1], data.data(), data.size()) > 0; });
        const auto p = imported(5);
        ::close(ends[0]); // as when the process ends
        writer.join();
        std::signal(SIGPIPE, SIG_DFL);
        CHECK(p.code == 1);
        CHECK(p.err == "Could not import the preset. It is larger than 64 MB.\n");
        CHECK(p.seconds < 5);
    }
    SECTION("never closed: it gives up, whether something arrives or not")
    {
        const bool silent = GENERATE(true, false);
        auto writer = feed([&, silent] { ::usleep(5000); return silent || ::write(ends[1], " ", 1) == 1; });
        const auto p = imported(0.2);
        stop = true;
        writer.join();
        CHECK(p.code == 1);
        CHECK(p.err.startsWith("The input did not end within "));
        CHECK(p.seconds >= 0.39);
        CHECK(p.seconds < 2);
    }
    CHECK(f.store.presetNames().size() == (f.store.listedName("Copy").isNotEmpty() ? 2 : 1));
    CHECK(f.c.size() == 1);
}

// macOS reports the end of a named pipe to select(), but not to poll().
TEST_CASE("cli: import reads a named pipe", "[cli]")
{
    CliRig f;
    f.save("Voice", { "gate" });
    const auto json = bytesOf(f.run({ "preset", "export", "Voice" }).text);
    Served app(f);
    const auto path = f.dir.getChildFile("fifo").getFullPathName();
    REQUIRE(::mkfifo(path.toRawUTF8(), 0600) == 0);
    const int pause = GENERATE(0, 300); // before the writer closes it
    CAPTURE(pause);
    std::thread writer([&]
    {
        const int to = ::open(path.toRawUTF8(), O_WRONLY);
        CHECK(::write(to, json.getData(), json.getSize()) == (ssize_t) json.getSize());
        juce::Thread::sleep(pause);
        ::close(to);
    });
    const auto p = command({ "preset", "import", "Copy" }, app.name, 1, true, std::fopen(path.toRawUTF8(), "r"));
    writer.join();
    CHECK(p.err.isEmpty());
    CHECK(p.out == "Copy\n");
    CHECK(p.seconds < 1.5);
}

TEST_CASE("cli: an input that select() cannot watch is refused, not read past its limit", "[cli]")
{
    CliRig f;
    Served app(f);
    rlimit files {};
    ::getrlimit(RLIMIT_NOFILE, &files);
    auto more = files;
    more.rlim_cur = 2048;
    REQUIRE(::setrlimit(RLIMIT_NOFILE, &more) == 0);
    const int silent = ::open("/dev/null", O_RDONLY), high = ::dup2(silent, 1500);
    ::close(silent);
    REQUIRE(high == 1500);
    const auto p = command({ "preset", "import" }, app.name, 5, true, ::fdopen(high, "r"));
    ::close(high);
    ::setrlimit(RLIMIT_NOFILE, &files);
    CHECK(p.code == 1);
    CHECK(p.err == "Could not read the input.\n");
}

TEST_CASE("cli: import does not read before it knows that the app is there", "[cli]")
{
    int ends[2];
    REQUIRE(::pipe(ends) == 0); // never written, never closed
    const auto none = command({ "preset", "import" }, randomName(), 5, false, ::fdopen(ends[0], "r"));
    CHECK(none.code == 3);
    CHECK(none.err == "MicChain is not running, or it is still starting.\n");
    CHECK(none.seconds < 1);

    CliRig f;
    Served app(f);
    const int screen = ::posix_openpt(O_RDWR | O_NOCTTY);
    REQUIRE((::grantpt(screen) == 0 && ::unlockpt(screen) == 0));
    const auto typed = command({ "preset", "import" }, app.name, 5, true, ::fdopen(::open(::ptsname(screen), O_RDWR | O_NOCTTY), "r")); // no file given: it must not wait for one
    ::close(screen);
    CHECK(typed.code == 2);
    CHECK(typed.err == "Give the preset file as the input: micchain preset import < FILE\n");
    CHECK(typed.seconds < 1);
    auto* folder = std::fopen("/", "r");
    REQUIRE(folder != nullptr);
    CHECK(command({ "preset", "import" }, app.name, 5, true, folder).err == "Could not read the input.\n");
    std::fclose(folder);
    CHECK(command({ "preset", "import" }, app.name, 5, true, std::fopen("/dev/null", "r")).code == 1);
}

// ---- input and output

namespace
{
struct DeviceRig : CliRig
{
    StringArray mics, sinks;
    DeviceRig()
    {
        model.devices = { { "MIC-1", "MacBook Microphone", 1, 0 }, { "USB-A", "USB Mic", 2, 0 }, { "USB-B", "USB Mic", 2, 0 },
                          { "AIR-IN", "AirPods", 1, 0 }, { "AIR-OUT", "AirPods", 0, 2 }, { "BH", "BlackHole 2ch", 2, 2 }, { "SPK", "Speakers", 0, 2 } };
        model.bluetoothUids = { "AIR-IN", "AIR-OUT" };
        model.micUid = model.defaultInputUid = "MIC-1";
        model.micFollowsDefault = true;
        model.sinkUid = "BH";
        w.header.onMicChanged = [this](String uid)
        {
            mics.add(uid);
            model.micFollowsDefault = uid.isEmpty();
            model.micUid = uid.isEmpty() ? model.defaultInputUid : uid;
        };
        w.header.onSinkChanged = [this](String uid) { sinks.add(uid); model.sinkUid = uid; };
        w.header.pollModel = [this] // the status as Main.cpp builds it, unless a test sets one
        {
            auto m = model;
            if (running) m.status = runningStatus(m.sinkUid, LatencyInputs(), 64, false);
            for (auto& extra : outputWarnings(m)) m.status << " | " << extra;
            return m;
        };
    }
    bool running = true;
};
const String feedback = "Output goes to a real device - watch for feedback if the mic can hear it", bluetooth = "Bluetooth output adds latency to the main path";
}

TEST_CASE("cli: input and output list the devices as the window does", "[cli]")
{
    DeviceRig f;
    f.check({ "input" }, 0, "*\tDefault (MacBook Microphone)\tdefault\n-\tMacBook Microphone\tMIC-1\n-\tUSB Mic\tUSB-A\n-\tUSB Mic\tUSB-B\n-\tAirPods\tAIR-IN");
    f.check({ "output" }, 0, "-\tAirPods (Bluetooth)\tAIR-OUT\n*\tBlackHole 2ch\tBH\n-\tSpeakers\tSPK");
    f.model.micFollowsDefault = false;
    f.model.micUid = "USB-B";
    CHECK(f.run({ "input" }).text.contains("*\tUSB Mic\tUSB-B"));
    f.model.micUid = "GONE"; // chosen, but unplugged
    CHECK_FALSE(f.run({ "input" }).text.contains("*"));
    f.model.devices.push_back({ "X\t\x1b[2J", "Evil\nName\x1b[31m", 1, 0 });
    CHECK(f.run({ "input" }).text.endsWith("-\tEvil Name[31m\tX [2J"));
    CHECK(f.mics.isEmpty());
}

TEST_CASE("cli: input and output choose by name or uid", "[cli]")
{
    DeviceRig f;
    f.check({ "input", "AirPods" }, 0, "");
    CHECK(f.mics == StringArray { "AIR-IN" });
    CHECK(f.w.header.currentModel().micUid == "AIR-IN");
    CHECK(f.w.inspector.micBox().getNumItems() >= 0);
    f.check({ "input", "default" }, 0, "");
    f.check({ "input", "Default (MacBook Microphone)" }, 0, ""); // as it is listed
    f.check({ "input", "USB-B" }, 0, "");
    CHECK(f.mics == StringArray { "AIR-IN", "", "", "USB-B" });
    f.check({ "output", "AirPods (Bluetooth)" }, 0, feedback + " | " + bluetooth);
    f.check({ "output", "AirPods" }, 0, feedback + " | " + bluetooth);
    f.check({ "output", "SPK" }, 0, feedback);
    f.model.sinkUid = "BH";
    CHECK(f.sinks == StringArray { "AIR-OUT", "AIR-OUT", "SPK" });
    f.check({ "input", "Default" }, 0, "");
    CHECK(f.mics[4] == "");
    f.model.devices.push_back({ "OWN", "Default", 1, 0 }); // a device's own name goes first
    f.check({ "input", "Default" }, 0, "");
    f.check({ "input", "DEFAULT" }, 0, "");
    f.check({ "input", "default" }, 0, "");
    f.model.devices.back() = { "ODD", "Odd\x01\tMic", 1, 0 };
    f.check({ "input", "Odd\x01\tMic" }, 0, ""); // as it is, and as it is listed
    f.check({ "input", "Odd Mic" }, 0, "");
    CHECK(f.mics.joinIntoString(",") == "AIR-IN,,,USB-B,,OWN,,,ODD,ODD");
    f.model.devices.pop_back();

    f.mics.clear();
    f.sinks.clear();
    f.check({ "input", "USB Mic" }, 1, "More than one input is called \"USB Mic\". Choose it by its UID: \"USB-A\", \"USB-B\".");
    f.check({ "output", "default" }, 1, "There is no output \"default\". The outputs are: \"AirPods (Bluetooth)\", \"BlackHole 2ch\", \"Speakers\".");
    for (auto* unknown : { "", "GONE", "Speakers", "SPK" }) CHECK(f.run({ "input", unknown }).code == 1); // the output is no input
    CHECK(f.run({ "output", "USB-B" }).code == 1);
    CHECK(f.run({ "input", String::repeatedString("a", 900000) }).text.length() < 700);
    CHECK(f.mics.isEmpty());
    CHECK(f.sinks.isEmpty());
    f.model.devices.clear();
    f.check({ "output", "Speakers" }, 1, "There is no output \"Speakers\". There are no outputs.");
}

TEST_CASE("cli: input and output print the window's warnings as warnings", "[cli]")
{
    DeviceRig f;
    Served app(f);
    const auto warned = [&](const StringArray& args, const String& warning)
    {
        CAPTURE(args.joinIntoString(" "));
        const auto p = command(args, app.name);
        CHECK(f.w.header.currentModel().status.contains(" | computed >= ")); // the audio runs, and this is no warning
        CHECK(p.code == 0);
        CHECK(p.out.isEmpty());
        CHECK(p.err == warning);
    };
    warned({ "output", "BlackHole 2ch" }, "");
    warned({ "input", "USB-A" }, "");
    warned({ "output", "SPK" }, feedback + "\n");
    warned({ "input", "USB-B" }, feedback + "\n");
    warned({ "output", "AIR-OUT" }, feedback + " | " + bluetooth + "\n");
    f.model.listenMode = ListenMode::Auto;
    f.model.autoAvailable = false;
    warned({ "output", "SPK" }, "Auto needs a virtual output like BlackHole - running as On\n" + feedback + "\n");
    CHECK(command({ "output" }, app.name).out.contains("Speakers\tSPK\n")); // a list is a result
}

TEST_CASE("cli: a choice succeeded also if its warning cannot be written", "[cli]") // micchain output SPK 2>&-
{
    DeviceRig f;
    Served app(f);
    int code = -1;
    std::atomic<bool> done { false };
    std::thread t([&]
    {
        auto *out = std::tmpfile(), *closed = std::fopen("/dev/null", "r");
        code = commandMain({ "output", "SPK" }, stdin, out, closed, app.name, 5);
        std::fclose(out);
        std::fclose(closed);
        done = true;
    });
    CHECK(pumpUntil([&] { return done.load(); }));
    t.join();
    CHECK(code == 0);
    CHECK(f.sinks == StringArray { "SPK" });
}

TEST_CASE("cli: input and output report audio that cannot start, and keep the choice", "[cli]")
{
    DeviceRig f;
    f.running = false;
    for (auto* status : { "Error: No microphone", "Error: microphone access is off", "Waiting for microphone access" })
    {
        f.model.status = status;
        f.check({ "input", "USB-A" }, 1, String(status) + "\nThe choice was kept.");
        f.check({ "output", "SPK" }, 1, status + (" | " + feedback) + "\nThe choice was kept.");
        CHECK(f.model.micUid == "USB-A");
        CHECK(f.model.sinkUid == "SPK");
        f.model.sinkUid = "BH";
    }
    for (auto* status : { "Stopped (mic released)", "Auto: waiting for an app to use BlackHole", "Auto: running (used by X)" })
    {
        f.model.status = status;
        f.check({ "input", "USB-A" }, 0, "");
        f.check({ "output", "SPK" }, 0, feedback);
        f.model.sinkUid = "BH";
    }
}

// ---- node

TEST_CASE("cli: node lists, enables and disables", "[cli]")
{
    CliRig f;
    f.check({ "node" }, 0, "");
    f.check({ "node", "1", "on" }, 1, "There is no node \"1\". The chain is empty.");
    const auto plugin = f.addPlugin("Example\tEQ", "Maker");
    f.r.setFallback([](const String& id) { return std::make_unique<PlaceholderNode>(id, "gone", "Old\x1b[1mOne"); });
    f.c.loadEntries({ { "gate" }, { plugin }, { "plugin:x" }, { "gate", true } });
    f.check({ "node" }, 0, "1\ton\tNoise Gate\n2\ton\tExample EQ\n3\tmissing\tMissing: Old[1mOne\n4\toff\tNoise Gate");

    f.check({ "node", "1", "off" }, 0, "");
    f.check({ "node", "2", "off" }, 0, "");
    f.check({ "node", "4", "on" }, 0, "");
    f.check({ "node", "4", "on" }, 0, "");
    CHECK(f.run({ "node" }).text.startsWith("1\toff\tNoise Gate\n2\toff\tExample EQ\n3\tmissing"));
    CHECK(f.run({ "node" }).text.endsWith("4\ton\tNoise Gate"));
    f.w.canvas.nodeTile(0)->updateMeters(); // what the window's timer does
    CHECK(f.w.canvas.nodeTile(0)->isBypassed());

    for (auto& args : { StringArray { "node", "3" }, StringArray { "node", "3", "on" }, StringArray { "node", "3", "off" }, StringArray { "node", "3", "gain", "1" } })
        f.check(args, 1, "\"Missing: Old[1mOne\" could not be loaded. It cannot be enabled, disabled or changed.");
    for (auto* n : { "0", "5", "-1", "1.0", "x", "", "99999999999999999999", " 1" })
    {
        CAPTURE(n);
        CHECK(f.run({ "node", n, "off" }).code == 1);
        CHECK(f.run({ "node", n }).text == "There is no node " + String(n).quoted() + ". The nodes are 1 to 4.");
    }
    CHECK(f.c.size() == 4);
}

TEST_CASE("cli: node settings are read and written in their own units", "[cli]")
{
    CliRig f;
    f.c.loadEntries({ { "gate" }, { "compressor" }, { "eq" }, { "pitch" }, { f.addPlugin("Example", "Maker") } });
    f.check({ "node", "1" }, 0, "threshold\t-50.0\t-80.0 to 0.0 dB\nrange\t40.0\t0.0 to 80.0 dB\nattack\t1.0\t0.1 to 50.0 ms\nhold\t50.0\t0.0 to 500.0 ms\n"
                                "release\t100.0\t5.0 to 1000.0 ms\nhysteresis\t4.0\t0.0 to 12.0 dB");
    CHECK(f.run({ "node", "2" }).text.endsWith("detector\tPeak\tPeak, RMS"));
    CHECK(f.run({ "node", "2" }).text.contains("ratio\t4.00\t1.00 to 20.00\n"));
    CHECK(f.run({ "node", "3" }).text.startsWith("b1_on\toff\ton, off\nb1_freq\t80.0\t20.0 to 500 Hz\n"));
    f.check({ "node", "4" }, 0, "pitch\t-1.0\t-3.0 to 0.0 st, in steps of 0.1\nformant\t0.0\t-3.0 to 0.0 st, in steps of 0.1");

    const auto value = [&](int node, const String& id) { return f.c.liveNode(f.c.entryId(node - 1))->apvts.getRawParameterValue(id)->load(); };
    f.w.select(f.c.entryId(0)); // its settings are open in the window
    auto* slider = dynamic_cast<juce::Slider*>(f.w.inspector.control("threshold"));
    REQUIRE(slider != nullptr);
    AutoSaver autoSaver(f.c, f.store);
    f.check({ "node", "1", "threshold", "-45" }, 0, "");
    CHECK(value(1, "threshold") == -45.f);
    CHECK(slider->getValue() == -45.0);
    CHECK(slider->getTextFromValue(slider->getValue()) == "-45.0");
    autoSaver.flush();
    CHECK(f.store.currentFile().loadFileAsString().contains("id=\"threshold\" value=\"-45.0\""));

    f.check({ "node", "2", "detector", "rms" }, 0, "");
    CHECK(value(2, "detector") == 1.f);
    f.check({ "node", "3", "b1_on", "on" }, 0, "");
    CHECK(value(3, "b1_on") == 1.f);
    f.check({ "node", "3", "b2_freq", "1.5e2" }, 0, "");
    CHECK(value(3, "b2_freq") == Catch::Approx(150.f));
    f.check({ "node", "4", "pitch", "-1.26" }, 0, ""); // the nearest step, as in the window
    CHECK(value(4, "pitch") == Catch::Approx(-1.3f));

    const auto before = xmlOf(toValueTree(f.c));
    f.check({ "node", "1", "threshold", "1" }, 1, "\"1\" is not allowed for threshold. Allowed: -80.0 to 0.0 dB.");
    for (auto& bad : { String("nan"), String("-nan"), String("inf"), String("-inf"), String("1e99"), String("-80.01"), String("0.001"), String("x"), String(), String("-45dB"), String("-45 dB"),
                       String("-45,5"), String("-1e4294967297"), String("-1E4294967296"), String("-1e-4294967296"), String("0x1"), String("--5"), String("on"), String("\x1b[2J"), String::repeatedString("9", 900000) })
    {
        const auto r = f.run({ "node", "1", "threshold", bad });
        CHECK(r.code == 1);
        CHECK(r.text.endsWith(" is not allowed for threshold. Allowed: -80.0 to 0.0 dB."));
        CHECK_FALSE(r.text.containsChar(0x1b));
        CHECK(r.text.length() < 400);
    }
    for (auto* number : { "1e5", "1E-05", "-1.5e+038" }) CHECK(isNumber(number));
    f.check({ "node", "2", "detector", "1" }, 1, "\"1\" is not allowed for detector. Allowed: Peak, RMS.");
    f.check({ "node", "3", "b1_on", "1" }, 1, "\"1\" is not allowed for b1_on. Allowed: on, off.");
    f.check({ "node", "4", "speed", "1" }, 1, "\"Pitch Shift\" has no setting \"speed\". Its settings are: pitch, formant.");
    for (auto& args : { StringArray { "node", "5" }, StringArray { "node", "5", "gain", "1" } })
        f.check(args, 1, "\"Example\" is a plugin. Its settings are in its own window.");
    CHECK(xmlOf(toValueTree(f.c)) == before);
}

// Every setting of every built-in node: the ends that are shown can be set, and nothing past them.
TEST_CASE("cli: no setting goes past what the window's slider allows", "[cli]")
{
    CliRig f;
    for (auto* type : { "gain", "gate", "eq", "compressor", "limiter", "deesser", "pitch" })
    {
        CAPTURE(type);
        f.c.loadEntries({ { type } });
        auto* node = f.c.liveNode(f.c.entryId(0));
        REQUIRE(node != nullptr);
        for (auto* any : node->getParameters())
        {
            auto* p = dynamic_cast<juce::AudioParameterFloat*>(any);
            if (p == nullptr) continue;
            CAPTURE(p->paramID);
            const auto line = ("\n" + f.run({ "node", "1" }).text).fromFirstOccurrenceOf("\n" + p->paramID + "\t", false, false).upToFirstOccurrenceOf("\n", false, false);
            const auto range = line.fromFirstOccurrenceOf("\t", false, false);
            const auto low = range.upToFirstOccurrenceOf(" to ", false, false), high = range.fromFirstOccurrenceOf(" to ", false, false).upToFirstOccurrenceOf(" ", false, false);
            CHECK(f.run({ "node", "1", p->paramID, high }).code == 0);
            CHECK(p->get() == p->range.end);
            CHECK(f.run({ "node", "1", p->paramID, low }).code == 0);
            CHECK(p->get() == p->range.start);
            CHECK(f.run({ "node", "1", p->paramID, String(low.getDoubleValue() - 0.01, 2) }).code == 1);
            CHECK(f.run({ "node", "1", p->paramID, String(high.getDoubleValue() + 0.01, 2) }).code == 1);
            CHECK(p->get() == p->range.start);
        }
    }
}

// The command must sound exactly like a click on the slider or the checkbox: same path, same smoothing, no gap.
TEST_CASE("cli: a changed node sounds the same as when it is changed in the window", "[cli]")
{
    const auto [type, id, text] = GENERATE(table<const char*, const char*, const char*>({
        { "gain", "gain", "24" }, { "compressor", "makeup", "24" }, { "eq", "b3_gain", "18" }, { "limiter", "ceiling", "-24" }, { "compressor", "", "off" } }));
    CAPTURE(type, id);
    CliRig byCommand, byWindow;
    for (auto* f : { &byCommand, &byWindow })
    {
        f->c.loadEntries({ { type } });
        for (int i = 0; i < kBlock; ++i) f->rig.in[(size_t) i] = 0.9f * std::sin(juce::MathConstants<float>::twoPi * (float) i / kBlock); // 750 Hz
        f->rig.blocks(1000);
        f->w.select(f->c.entryId(0));
    }
    const auto before = byCommand.rig.out1;
    if (String(id).isEmpty())
    {
        byCommand.check({ "node", "1", text }, 0, "");
        auto& box = byWindow.w.canvas.nodeTile(0)->bypassButton();
        box.setToggleState(false, juce::dontSendNotification);
        box.onClick();
    }
    else
    {
        byCommand.check({ "node", "1", id, text }, 0, "");
        dynamic_cast<juce::Slider*>(byWindow.w.inspector.control(id))->setValue(String(text).getDoubleValue(), juce::sendNotificationSync);
    }
    for (int i = 0; i < 100; ++i)
    {
        byCommand.rig.block();
        byWindow.rig.block();
        REQUIRE(byCommand.rig.out1 == byWindow.rig.out1);
    }
    CHECK(byCommand.rig.out1 != before);
}

TEST_CASE("cli: every command but mute is refused while the chain or the audio is busy", "[cli]")
{
    DeviceRig f;
    f.save("Voice", { "gate" });
    const auto json = bytesOf(f.run({ "preset", "export", "Voice" }).text);
    const auto before = xmlOf(toValueTree(f.c));
    for (auto& args : { StringArray { "preset", "import", "New" }, StringArray { "preset", "export", "Voice" }, StringArray { "input", "USB-A" }, StringArray { "output", "SPK" },
                        StringArray { "node", "1", "off" }, StringArray { "node", "1", "threshold", "-10" }, StringArray { "preset", "select", "Voice" }, StringArray { "login", "on" } })
    {
        CAPTURE(args.joinIntoString(" "));
        const auto input = args[1] == "import" ? json : juce::MemoryBlock();
        CHECK(codeOf(answerCommand(commandRequest(args, inTime(), appVersionLabel(), input), true, [&](const StringArray& a, const juce::MemoryBlock& input) { return f.run(a, input); })) == 1);
    }
    CHECK(f.store.presetNames() == StringArray { "Voice" });
    CHECK(f.mics.isEmpty());
    CHECK(f.sinks.isEmpty());
    CHECK_FALSE(f.login);
    CHECK(xmlOf(toValueTree(f.c)) == before);
}
