#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <optional>
#include <sys/socket.h>
#include "ContentFixture.h"
#include "persistence/PresetFile.h"
#include "persistence/PresetLink.h"
using namespace micchain;
using namespace micchain::test;

namespace
{
juce::MemoryBlock bytes(const juce::String& text) { return { text.toRawUTF8(), text.getNumBytesAsUTF8() }; }
ImportedPreset parse(const juce::String& text) { return presetFromJson(bytes(text)); }
juce::String xml(const juce::ValueTree& t) { return t.isValid() ? t.createXml()->toString() : juce::String(); }
juce::String state(const juce::String& text) { return juce::MemoryBlock(text.toRawUTF8(), text.getNumBytesAsUTF8()).toBase64Encoding(); }

juce::ValueTree pluginNode(const juce::PluginDescription& d, const juce::String& data = state("settings"))
{
    juce::ValueTree node("Node"), plugin("Plugin");
    node.setProperty("typeId", typeOf(d), nullptr);
    node.setProperty("bypassed", "0", nullptr);
    plugin.setProperty("description", d.createXml()->toString(), nullptr);
    plugin.setProperty("state", data, nullptr);
    node.addChild(plugin, -1, nullptr);
    return node;
}
juce::ValueTree rootOf(std::initializer_list<juce::ValueTree> nodes)
{
    juce::ValueTree root("MicChain"), chain("Chain");
    root.setProperty("version", "1", nullptr);
    for (auto& n : nodes) chain.addChild(n.createCopy(), -1, nullptr);
    root.addChild(chain, -1, nullptr);
    return root;
}
juce::PluginDescription savedIn(const juce::ValueTree& root, int node)
{
    juce::PluginDescription d;
    const auto x = juce::parseXML(root.getChild(0).getChild(node).getChild(0)["description"].toString());
    REQUIRE(x != nullptr);
    REQUIRE(d.loadFromXml(*x));
    return d;
}
// A preset file with the given nodes; `extra` is put beside the chain.
juce::String file(const juce::String& nodes = {}, const juce::String& extra = {})
{
    return R"({"format": "MicChain preset", "version": 1, "name": "Voice", )" + (extra.isEmpty() ? juce::String() : extra + ", ")
           + R"("chain": {"type": "Chain", "properties": {}, "children": [)" + nodes + "]}}";
}
const juce::String gate = R"({"type": "Node", "properties": {"typeId": "gate", "bypassed": "0"}, "children": []})";
juce::String nodes(int count)
{
    juce::StringArray all;
    for (int i = 0; i < count; ++i) all.add(gate);
    return all.joinIntoString(",");
}
juce::String nested(int levels) { return juce::String::repeatedString("[", levels) + juce::String::repeatedString("]", levels); }
}

TEST_CASE("preset file: a chain survives export and import", "[preset]")
{
    ContentRig f;
    f.c.insert(0, "gain");
    f.c.insert(1, "compressor");
    f.c.liveNode(f.c.entryId(1))->setBypassed(true);
    auto root = toValueTree(f.c);
    auto d = desc(juce::String::fromUTF8("Echo <\"&> \xc3\xa9 \xf0\x9f\x8e\xa4"), "Maker\ttwo\nlines");
    root.getChild(0).addChild(pluginNode(d), -1, nullptr);
    const auto name = juce::String::fromUTF8("Voix \xc3\xa9t\xc3\xa9 \xf0\x9f\x8e\xa4 \"quoted\"");
    const auto json = presetToJson(name, root);
    CHECK(json.contains("MicChain preset"));
    CHECK(json.contains(juce::String::fromUTF8("Voix \xc3\xa9t\xc3\xa9"))); // readable, not \u escapes
    const auto back = parse(json);
    REQUIRE(back.error.isEmpty());
    CHECK(back.name == name);
    CHECK(xml(back.tree) == xml(root));
}

TEST_CASE("preset file: plugins are listed once and no home path is exported", "[preset]")
{
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName();
    auto with = [](const char* name, const juce::String& path) { auto d = desc(name, "Maker"); d.fileOrIdentifier = path; d.version = "1.2"; return d; };
    const auto inHome = with("A", home + "/Library/Audio/Plug-Ins/VST3/A.vst3");
    const auto elsewhere = with("B", home + "/Documents/Secret Client/B.vst3");
    const auto volume = with("C", "/Volumes/Disk of Bob/C.vst3");
    const auto system = with("D", "/Library/Audio/Plug-Ins/VST3/D.vst3");
    const auto unit = with("E", "AudioUnit:Effects/aufx,abcd,efgh");
    const auto json = presetToJson("Voice", rootOf({ pluginNode(inHome), pluginNode(inHome), pluginNode(elsewhere), pluginNode(volume),
                                                    pluginNode(system), pluginNode(unit) }));
    CHECK_FALSE(json.contains(home));
    CHECK_FALSE(json.contains("Secret Client"));
    CHECK_FALSE(json.contains("Disk of Bob"));
    CHECK_FALSE(json.contains(typeOf(elsewhere))); // the id holds a hash of the path
    const auto listed = juce::JSON::parse(json)["plugins"];
    REQUIRE(listed.size() == 5);
    CHECK(listed[0]["name"].toString() == "A");
    CHECK(listed[0]["manufacturer"].toString() == "Maker");
    CHECK(listed[0]["format"].toString() == "Fake");
    CHECK(listed[0]["version"].toString() == "1.2");

    const auto back = parse(json);
    REQUIRE(back.error.isEmpty());
    auto tree = back.tree;
    matchPlugins(tree, {});
    CHECK(savedIn(tree, 0).fileOrIdentifier == inHome.fileOrIdentifier); // "~" is the home folder here
    CHECK(savedIn(tree, 2).fileOrIdentifier == "B.vst3");
    CHECK(savedIn(tree, 3).fileOrIdentifier == "C.vst3");
    CHECK(savedIn(tree, 4).fileOrIdentifier == system.fileOrIdentifier);
    CHECK(savedIn(tree, 5).fileOrIdentifier == unit.fileOrIdentifier);
}

TEST_CASE("preset file: root properties other than the version are neither exported nor imported", "[preset]")
{
    auto root = rootOf({});
    root.setProperty("inputDeviceUid", "Bob's microphone", nullptr);
    CHECK_FALSE(presetToJson("Voice", root).contains("Bob"));
    const auto back = parse(file({}, R"("inputDeviceUid": "x", "properties": {"monitorGainDb": "0"})"));
    REQUIRE(back.error.isEmpty());
    CHECK(back.tree.getNumProperties() == 1);
    CHECK((int) back.tree["version"] == 1);
    CHECK(back.tree.getNumChildren() == 1);
}

TEST_CASE("preset file: a file cut off anywhere loads completely or not at all", "[preset]")
{
    const auto root = rootOf({ pluginNode(desc("A", "Maker")) });
    const auto whole = bytes(presetToJson("Voice", root));
    REQUIRE(presetFromJson(whole).error.isEmpty());
    int loaded = 0;
    for (size_t n = 0; n < whole.getSize(); ++n)
        if (const auto cut = presetFromJson({ whole.getData(), n }); cut.error.isEmpty()) { CHECK(xml(cut.tree) == xml(root)); ++loaded; }
        else CHECK_FALSE(cut.tree.isValid());
    CHECK(loaded <= 2); // the last line break
}

TEST_CASE("preset file: damaged plugin data is refused", "[preset]")
{
    const auto d = desc("A", "Maker");
    auto refused = [&](const std::function<void(juce::ValueTree&)>& damage)
    {
        auto node = pluginNode(d);
        damage(node);
        return parse(presetToJson("Voice", rootOf({ node }))).error.isNotEmpty();
    };
    auto set = [&](const char* property, const juce::String& value)
    {
        return refused([&](juce::ValueTree& n) { n.getChild(0).setProperty(property, value, nullptr); });
    };
    CHECK_FALSE(refused([](juce::ValueTree&) {}));
    CHECK(set("description", ""));
    CHECK(set("description", "<PLUGIN name=\"A\""));
    CHECK(set("description", "<OTHER/>"));
    const auto good = state("settings");
    CHECK(set("state", good.dropLastCharacters(1)));
    CHECK(set("state", "no dot"));
    CHECK(set("state", "999999999999999999.A"));
    CHECK(set("state", "-3.AAAA"));
    CHECK_FALSE(set("state", ""));
    // one node holds one thing, and a plugin node holds a plugin
    CHECK(refused([](juce::ValueTree& n) { n.addChild(n.getChild(0).createCopy(), -1, nullptr); }));
    CHECK(refused([](juce::ValueTree& n) { n.removeChild(0, nullptr); n.addChild(juce::ValueTree("Other"), -1, nullptr); }));
    // a missing plugin that never had settings
    CHECK_FALSE(refused([](juce::ValueTree& n) { n.removeChild(0, nullptr); n.addChild(juce::ValueTree("Placeholder"), -1, nullptr); }));
}

TEST_CASE("preset file: a newer version has its own message", "[preset]")
{
    for (auto* version : { "2", "4294967297", "1.5" })
        CHECK(parse(file().replace("\"version\": 1", juce::String("\"version\": ") + version)).error.contains("newer version of MicChain"));
}

TEST_CASE("preset file: other JSON and HTML are refused", "[preset]")
{
    REQUIRE(parse(file()).error.isEmpty());
    for (auto text : { juce::String(), juce::String("{}"), juce::String("[]"), juce::String("5"), juce::String("<!DOCTYPE html><html></html>"),
                       file().replace("MicChain preset", "Other"), file().replace("\"version\": 1", "\"version\": \"1\""),
                       file().replace("\"version\": 1", "\"version\": 0"), file().replace("\"Chain\"", "\"Other\""),
                       file(gate).replace("\"Node\"", "\"Other\""), file(gate).replace("\"0\"", "false"),
                       file(gate).replace("\"children\": []", "\"children\": {}"), juce::String(R"({"format": "MicChain preset", "version": 1})") })
    {
        CAPTURE(text);
        const auto got = parse(text);
        CHECK(got.error.isNotEmpty());
        CHECK_FALSE(got.tree.isValid());
    }
    const char invalidUtf8[] = "{\"format\": \"\xff\xfe\"}";
    CHECK(presetFromJson({ invalidUtf8, sizeof(invalidUtf8) - 1 }).error.isNotEmpty());
    auto withMark = juce::MemoryBlock("\xef\xbb\xbf", 3); // some editors add a byte order mark
    withMark.append(bytes(file()).getData(), bytes(file()).getSize());
    CHECK(presetFromJson(withMark).error.isEmpty());
}

TEST_CASE("preset file: deep nesting, too many nodes and too much data are refused", "[preset]")
{
    // the file is level 1
    CHECK(parse(file({}, "\"extra\": " + nested(31))).error.isEmpty());
    CHECK(parse(file({}, "\"extra\": " + nested(32))).error.isNotEmpty());
    CHECK(parse(juce::String::repeatedString("[", 200000)).error.isNotEmpty());
    CHECK(parse(R"({"a": 'x"', "b": )" + juce::String::repeatedString("[", 200000)).error.isNotEmpty());
    CHECK(parse(file(nodes(100))).error.isEmpty());
    CHECK(parse(file(nodes(101))).error.contains("100 nodes"));
    CHECK(parse(file({}, "\"extra\": [" + juce::String::repeatedString("1,", 60000) + "1]")).error.isNotEmpty()); // JUCE's reader slows down badly
    juce::MemoryBlock big(maxPresetFileBytes + 1, false);
    big.fillWith(' ');
    big.copyFrom(file().toRawUTF8(), 0, file().getNumBytesAsUTF8());
    CHECK(presetFromJson(big).error.contains("64 MB"));
    juce::MemoryInputStream in(big, false);
    CHECK(readPreset(in).error.contains("64 MB"));
    big.setSize(maxPresetFileBytes);
    CHECK(presetFromJson(big).error.isEmpty());
}

TEST_CASE("preset file: names that are not valid XML names are refused", "[preset]")
{
    auto node = [](const juce::String& type, const juce::String& property)
    {
        return R"({"type": "Node", "properties": {"typeId": "gate"}, "children": [{"type": ")" + type + R"(", "properties": {")" + property
               + R"(": "1"}}]})";
    };
    CHECK(parse(file(node("State", "value"))).error.isEmpty());
    for (auto* bad : { "a b", "1a", "a>b", "a\\\"b" })
    {
        CAPTURE(bad);
        CHECK(parse(file(node(bad, "value"))).error.isNotEmpty());
        CHECK(parse(file(node("State", bad))).error.isNotEmpty());
    }
    CHECK(parse(file(node("", "value"))).error.isNotEmpty());
    const auto binary = state("x"); // XML reads this back as binary data called "x"
    CHECK(parse(file(node("State", "base64:x").replace("\"1\"", "\"" + binary + "\""))).error.isNotEmpty());
}

TEST_CASE("preset file: the name is shortened and has no control characters", "[preset]")
{
    auto named = [](const juce::String& name) { return parse(file().replace("\"Voice\"", name)).name; };
    CHECK(named("\"" + juce::String::repeatedString("n", 10000) + "\"").length() == 200);
    const auto wide = named("\"" + juce::String::repeatedString(juce::String::fromUTF8("\xf0\x9f\x8e\xa4"), 100) + "\"");
    CHECK(wide.getNumBytesAsUTF8() == 200);
    CHECK(named(R"("a\nb\tc\u007f")") == "a b c");
    CHECK(named("5").isEmpty());
}

TEST_CASE("preset file: a plugin in another folder gets the local id and description", "[preset]")
{
    auto theirs = desc("A", "Maker"), mine = theirs;
    theirs.fileOrIdentifier = "/Library/Audio/Plug-Ins/VST3/A.vst3";
    mine.fileOrIdentifier = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName() + "/Library/Audio/Plug-Ins/VST3/A.vst3";
    juce::KnownPluginList known;
    known.addType(mine);
    auto tree = rootOf({ pluginNode(theirs) });
    const auto data = tree.getChild(0).getChild(0).getChild(0)["state"].toString();
    const auto got = matchPlugins(tree, known);
    CHECK(got.used == juce::StringArray { "A" });
    CHECK(got.missing.isEmpty());
    CHECK(tree.getChild(0).getChild(0)["typeId"].toString() == typeOf(mine));
    CHECK(savedIn(tree, 0).fileOrIdentifier == mine.fileOrIdentifier);
    CHECK(tree.getChild(0).getChild(0).getChild(0)["state"].toString() == data);
}

TEST_CASE("preset file: an unknown plugin keeps its state and is returned as missing", "[preset]")
{
    juce::KnownPluginList known;
    auto other = desc("A", "Maker");
    other.uniqueId += 1; // the same name is not enough
    known.addType(other);
    const auto before = rootOf({ pluginNode(desc("A", "Maker")), pluginNode(desc("A", "Maker")) });
    auto tree = before.createCopy();
    const auto got = matchPlugins(tree, known);
    CHECK(got.used == juce::StringArray { "A" });
    CHECK(got.missing == juce::StringArray { "A" });
    CHECK(xml(tree) == xml(before));
}

TEST_CASE("preset file: the id follows the description", "[preset]")
{
    const auto d = desc("A", "Maker"), elsewhere = desc("Other", "Maker");
    juce::KnownPluginList known;
    known.addType(d);
    known.addType(elsewhere);
    auto node = pluginNode(d);
    node.setProperty("typeId", typeOf(elsewhere), nullptr);
    auto tree = rootOf({ node });
    CHECK(matchPlugins(tree, known).used == juce::StringArray { "A" });
    CHECK(tree.getChild(0).getChild(0)["typeId"].toString() == typeOf(d));
}

TEST_CASE("preset file: a plugin without saved settings is named by its id", "[preset]")
{
    const auto d = desc("A", "Maker");
    juce::KnownPluginList known;
    known.addType(d);
    auto node = pluginNode(d);
    node.removeChild(0, nullptr);
    auto tree = rootOf({ node });
    auto got = matchPlugins(tree, known);
    CHECK(got.used == juce::StringArray { "A" });
    CHECK(got.missing.isEmpty());
    juce::KnownPluginList none;
    got = matchPlugins(tree, none);
    CHECK(got.used == juce::StringArray { typeOf(d) });
    CHECK(got.missing == got.used);
}

// ---- links -------------------------------------------------------------------------------------------------------------------------

TEST_CASE("preset link: only https is accepted", "[preset]")
{
    CHECK(isAllowedLink("https://example.com/a.json"));
    CHECK(isAllowedLink("HTTPS://example.com/a.json"));
    for (auto* bad : { "", "https://", "http://example.com/a.json", "file:///etc/passwd", "ftp://example.com/a", "example.com/a.json",
                       "http://127.0.0.1:80/a", "httpshttps://x" })
        CHECK_FALSE(isAllowedLink(bad));
    CHECK(isAllowedLink("http://127.0.0.1:80/a", true));
    CHECK_FALSE(isAllowedLink("http://127.0.0.1.example.com/a", true));
    CHECK_FALSE(isAllowedLink("http://127.0.0.1:80@example.com/a", true));
}

TEST_CASE("preset link: an HTTP error, a web page and more than 64 MB are refused", "[preset]")
{
    auto answer = [](int status, const juce::MemoryBlock& body)
    {
        juce::MemoryInputStream in(body, false);
        return presetFromResponse(status, in);
    };
    CHECK(answer(200, bytes(file())).error.isEmpty());
    CHECK(answer(404, bytes(file())).error.contains("404"));
    CHECK(answer(500, {}).error.contains("500"));
    CHECK(answer(200, bytes("<html><body>Sign in</body></html>")).error.contains("not a MicChain preset"));
    juce::MemoryBlock big(maxPresetFileBytes + 1, true);
    CHECK(answer(200, big).error.contains("64 MB"));
}

namespace
{
// A web server on this computer only. `answer` gets the path and returns the whole response; "" = say nothing until the end.
struct Server : juce::Thread
{
    juce::StreamingSocket listener;
    std::function<juce::String(const juce::String&)> answer;
    juce::StringArray paths; // read after the load is done
    std::atomic<bool> trickle { false };
    explicit Server(std::function<juce::String(const juce::String&)> a) : juce::Thread("test server"), answer(std::move(a))
    {
        REQUIRE(listener.createListener(0, "127.0.0.1"));
        startThread();
    }
    ~Server() override { signalThreadShouldExit(); listener.close(); stopThread(5000); }
    juce::String url(const juce::String& path) const { return "http://127.0.0.1:" + juce::String(listener.getBoundPort()) + path; }
    void run() override
    {
        std::vector<std::unique_ptr<juce::StreamingSocket>> open;
        while (!threadShouldExit())
        {
            std::unique_ptr<juce::StreamingSocket> s(listener.waitForNextConnection());
            if (s == nullptr) break;
            juce::MemoryOutputStream request;
            char c = 0;
            while (!request.toString().contains("\r\n\r\n") && s->waitUntilReady(true, 2000) == 1 && s->read(&c, 1, true) == 1) request.writeByte(c);
            const int noSignal = 1; // writing after the other side is gone must not end the test run
            setsockopt(s->getRawSocketHandle(), SOL_SOCKET, SO_NOSIGPIPE, &noSignal, sizeof(noSignal));
            const auto path = request.toString().fromFirstOccurrenceOf(" ", false, false).upToFirstOccurrenceOf(" ", false, false);
            paths.add(path);
            const auto out = answer(path);
            s->write(out.toRawUTF8(), (int) out.getNumBytesAsUTF8());
            while (trickle && !threadShouldExit() && s->write(" ", 1) == 1) wait(20); // never idle, never done
            if (out.isEmpty() || trickle) open.push_back(std::move(s));
        }
    }
};
juce::String ok(const juce::String& body)
{
    return "HTTP/1.1 200 OK\r\nContent-Length: " + juce::String(body.getNumBytesAsUTF8()) + "\r\nConnection: close\r\n\r\n" + body;
}
juce::String moved(const juce::String& to) { return "HTTP/1.1 302 Found\r\nLocation: " + to + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"; }
PresetLink::Limits local(int totalMs = 10000) { return { 10000, totalMs, 3, true }; }

// Runs the message loop until the load is done; an empty error and no tree if it never was.
ImportedPreset loaded(PresetLink& link, const juce::String& url, int waitMs = 15000)
{
    std::optional<ImportedPreset> got;
    link.load(url, [&](ImportedPreset p) { got = std::move(p); });
    CHECK_FALSE(got.has_value()); // load() returns at once
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) waitMs;
    while (!got && juce::Time::getMillisecondCounter() < end) juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    REQUIRE(got.has_value());
    return *got;
}
}

TEST_CASE("preset link: a preset is loaded from a server, also after redirects", "[preset]")
{
    Server server([](const juce::String& path)
    {
        if (path == "/dir/a.json") return ok(file(gate));
        if (path == "/absolute") return moved("/dir/relative");
        if (path == "/dir/relative") return moved("a.json");
        return juce::String("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    });
    PresetLink link(local());
    for (auto* path : { "/dir/a.json", "/absolute" })
    {
        const auto got = loaded(link, server.url(path));
        CHECK(got.error == "");
        CHECK(got.name == "Voice");
        CHECK(got.tree.getChild(0).getNumChildren() == 1);
    }
    CHECK(loaded(link, server.url("/nothing")).error.contains("404"));
}

TEST_CASE("preset link: redirects are limited and never leave https", "[preset]")
{
    Server server([](const juce::String& path)
    {
        return moved(path == "/away" ? "http://example.invalid/a.json" : path == "/file" ? "file:///etc/hosts" : "/again");
    });
    PresetLink link(local());
    CHECK(loaded(link, server.url("/away")).error.contains("https://"));
    CHECK(loaded(link, server.url("/file")).error.isNotEmpty()); // the system refuses this one itself
    server.paths.clear();
    CHECK(loaded(link, server.url("/loop")).error.contains("redirect"));
    CHECK(server.paths.size() == 4); // the link and 3 redirects
}

TEST_CASE("preset link: http is refused, and a server that is not there is reported", "[preset]")
{
    Server server([](const juce::String&) { return ok(file()); });
    PresetLink strict;
    CHECK(loaded(strict, server.url("/a.json")).error.contains("https://"));
    CHECK(server.paths.isEmpty());
    juce::String gone;
    {
        Server other([](const juce::String&) { return juce::String(); });
        gone = other.url("/a.json");
    }
    PresetLink link(local());
    CHECK(loaded(link, gone).error.isNotEmpty());
}

TEST_CASE("preset link: a download that takes too long is stopped", "[preset]")
{
    const bool silent = GENERATE(true, false);
    CAPTURE(silent);
    Server server([&](const juce::String&) { return silent ? juce::String() : juce::String("HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n{"); });
    server.trickle = !silent;
    PresetLink link(local(700));
    const auto start = juce::Time::getMillisecondCounter();
    CHECK(loaded(link, server.url("/a.json")).error.contains("too long"));
    CHECK(juce::Time::getMillisecondCounter() - start < 5000);
}

TEST_CASE("preset link: closing while a link loads does not wait for it or call back", "[preset]")
{
    const bool silent = GENERATE(true, false);
    const int after = GENERATE(0, 1, 300);
    CAPTURE(silent, after);
    Server server([&](const juce::String&) { return silent ? juce::String() : juce::String("HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n{"); });
    server.trickle = !silent;
    int calls = 0;
    auto link = std::make_unique<PresetLink>(local(60000));
    link->load(server.url("/a.json"), [&](ImportedPreset) { ++calls; });
    juce::Thread::sleep(after);
    const auto start = juce::Time::getMillisecondCounter();
    link.reset();
    CHECK(juce::Time::getMillisecondCounter() - start < 3000);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    CHECK(calls == 0);
}

TEST_CASE("preset link: a second link replaces the first", "[preset]")
{
    Server server([](const juce::String& path) { return path == "/slow" ? juce::String() : ok(file()); });
    PresetLink link(local(60000));
    int first = 0;
    link.load(server.url("/slow"), [&](ImportedPreset) { ++first; });
    juce::Thread::sleep(200);
    CHECK(loaded(link, server.url("/a.json")).error == "");
    CHECK(first == 0);
}
