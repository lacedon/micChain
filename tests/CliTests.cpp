// Issue #100: the commands of `micchain <command>`. The ports have random names: no test may reach a MicChain the user runs.
#include <algorithm>
#include <atomic>
#include <thread>
#include <sys/stat.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "ContentFixture.h"
#include "FileSizeLimit.h"
#include "PumpUntil.h"
#include "app/Cli.h"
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
    CliReply run(const StringArray& args)
    {
        return runCommand(args, w, { [this] { return login; }, [this](bool on) { ++loginChanges; if (loginProblem.isEmpty()) login = on; return loginProblem; },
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
Printed command(const StringArray& args, const String& port, double timeout = 5, bool pump = true)
{
    Printed p;
    auto *out = std::tmpfile(), *err = std::tmpfile();
    std::atomic<bool> done { false };
    std::thread t([&]
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        p.code = commandMain(args, out, err, port, timeout);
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
struct Received { bool ran = false; StringArray args; juce::MemoryBlock reply; };
Received receive(const juce::MemoryBlock& request, bool busy = false)
{
    Received r;
    r.reply = answerCommand(request, busy, [&](const StringArray& a) { r.ran = true; r.args = a; return CliReply { 0, "done" }; });
    return r;
}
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
        return answerCommand(r, false, [&](const StringArray& a) { return f.run(a); });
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
        code = codeOf(answerCommand(commandRequest({ "preset", "select", "A" }, inTime()), f.rig.e.isBusy(), [&](const StringArray& a) { return f.run(a); }));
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
        const auto ask = [&](const StringArray& args) { return codeOf(answerCommand(commandRequest(args, inTime()), f.rig.e.isBusy(), [&](const StringArray& a) { return f.run(a); })); };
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
    for (auto* line : { "micchain preset ", "micchain preset select NAME ", "micchain latency ", "micchain login [on|off] ", "micchain mute [on|off] ", "micchain help " })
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
                        StringArray { "nonsense" }, StringArray {} })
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
        return answerCommand(r, false, [&](const StringArray& a) { CHECK(a == args); return CliReply { 0, answer }; });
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
    platform::CommandPort port(name, maxRequestBytes, [&](const juce::MemoryBlock& r) { return answerCommand(r, false, [&](const StringArray&) { return reply; }); });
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
        return answerCommand(r, false, [&](const StringArray& a)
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
        return answerCommand(r, false, [&](const StringArray&) { ++runs; return CliReply(); });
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
        return answerCommand(r, false, [&](const StringArray&) { ++runs; return CliReply(); });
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
    CHECK(commandMain({ "help" }, readOnly, err, randomName()) == 1);
    std::fclose(readOnly);
    CHECK(contents(err) == "Could not write the whole output.\n");

    auto *full = std::tmpfile(), *problem = std::tmpfile();
    const auto code = [&]
    {
        const FileSizeLimit limit(10); // a full disk: noticed only when the buffer is written out
        return commandMain({ "help" }, full, problem, randomName());
    }();
    CHECK(code == 1); // out here, where a failure can be written
    std::fclose(full);
    std::fclose(problem);
}
