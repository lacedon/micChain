#include <catch2/catch_test_macros.hpp>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <dlfcn.h>
#include <unistd.h>
#include "ContentFixture.h"
#include "engine/PlaceholderNode.h"
#include "engine/PluginLoadGuard.h"
#include "persistence/PresetStore.h"
#include "persistence/AutoSaver.h"
using namespace micchain;
using namespace micchain::test;

namespace { bool failFsync = false; }
// Replaces the system's fsync in the test binary only, so a test can make a flush to disk fail.
extern "C" int fsync(int fd)
{
    static const auto real = reinterpret_cast<int (*)(int)>(dlsym(RTLD_NEXT, "fsync"));
    if (!failFsync) return real(fd);
    errno = EIO;
    return -1;
}

namespace
{
using Hook = std::function<void(const juce::String&)>; // "create", "state" or "prepare": where plugin code would run

struct HookedPlugin : Fake
{
    Hook hook;
    explicit HookedPlugin(Hook h) : Fake("Bad"), hook(std::move(h)) {}
    void prepareToPlay(double, int) override { hook("prepare"); }
    void setStateInformation(const void*, int) override { hook("state"); }
};

struct HookedFormat : juce::AudioPluginFormat
{
    Hook hook;
    bool fails = false;
    explicit HookedFormat(Hook h) : hook(std::move(h)) {}
    juce::String getName() const override { return "Fake"; }
    void findAllTypesForFile(juce::OwnedArray<juce::PluginDescription>&, const juce::String&) override {}
    bool fileMightContainThisPluginType(const juce::String&) override { return true; }
    juce::String getNameOfPluginFromIdentifier(const juce::String& s) override { return s; }
    bool pluginNeedsRescanning(const juce::PluginDescription&) override { return false; }
    bool doesPluginStillExist(const juce::PluginDescription&) override { return true; }
    bool canScanForPlugins() const override { return false; }
    bool isTrivialToScan() const override { return true; }
    juce::StringArray searchPathsForPlugins(const juce::FileSearchPath&, bool, bool) override { return {}; }
    juce::FileSearchPath getDefaultLocationsToSearch() override { return {}; }
    bool requiresUnblockedMessageThreadDuringCreation(const juce::PluginDescription&) const override { return false; }
    void createPluginInstance(const juce::PluginDescription&, double, int, PluginCreationCallback done) override
    {
        hook("create");
        if (fails) done(nullptr, "nope");
        else done(std::make_unique<HookedPlugin>(hook), {});
    }
};

const juce::String badId = typeOf(desc("Bad", "Acme"));

juce::ValueTree savedState()
{
    juce::ValueTree s("Plugin");
    s.setProperty("description", desc("Bad", "Acme").createXml()->toString(), nullptr);
    s.setProperty("state", juce::MemoryBlock("abc", 3).toBase64Encoding(), nullptr);
    return s;
}

// The app's wiring of guard, format and registry fallback, on the fixture's temp dir.
struct Host
{
    ContentRig& f;
    juce::String calls;
    Hook extra = [](const juce::String&) {};
    juce::AudioPluginFormatManager formats;
    HookedFormat* format;
    std::unique_ptr<PluginLoadGuard> guard;
    Host(ContentRig& rig, juce::File dir = {}) : f(rig)
    {
        format = new HookedFormat([this](const juce::String& stage) { calls << (calls.isEmpty() ? "" : ",") << stage; extra(stage); });
        formats.addFormat(format);
        f.known.addType(desc("Bad", "Acme"));
        guard = std::make_unique<PluginLoadGuard>(dir == juce::File() ? f.dir : dir);
        f.r.setFallback(makePluginFallback(f.known, formats, guard.get()));
    }
    void load() { f.c.loadEntries({ { "gain", false, {} }, { badId, true, savedState() } }); }
    NodeBase* bad() { return f.c.liveNode(f.c.entryId(1)); }
};

juce::File marker(const juce::File& dir) { return dir.getChildFile("plugin-loading.txt"); }
void leaveUnfinishedLoad(const juce::File& dir) { PluginLoadGuard(dir).begin(badId); }

// Every place of the tile that shows or reads out the node's name.
void checkTileNames(NodeTile& t, const juce::String& name)
{
    CHECK(t.getDisplayName() == name);
    CHECK(t.getTitle() == (t.isSelected() ? name + " (selected)" : name));
    CHECK(t.editButton().getTitle() == "Edit " + name);
    CHECK(t.bypassButton().getTitle() == "Enable " + name);
    CHECK(t.removeButton().getTitle() == "Remove " + name);
    CHECK(dynamic_cast<IconButton&>(t.removeButton()).getTooltip() == "Remove " + name);
    CHECK(t.moveUpButton().getTitle() == "Move " + name + " up");
    CHECK(t.moveDownButton().getTitle() == "Move " + name + " down");
}
}

TEST_CASE("PluginLoadGuard: a load that never ended is skipped by every later run until allowed", "[plugin][guard]")
{
    ContentRig f;
    {
        PluginLoadGuard g(f.dir);
        g.begin("plugin:ok"); g.end(); g.begin("plugin:X");
    }
    {
        PluginLoadGuard g(f.dir);
        CHECK(g.unreported() == juce::StringArray { "plugin:X" });
        g.reported();
        CHECK(g.isSkipped("plugin:X"));
        CHECK_FALSE(g.isSkipped("plugin:ok"));
    }
    {
        PluginLoadGuard g(f.dir);
        CHECK(g.unreported().isEmpty());
        CHECK(g.isSkipped("plugin:X"));
        g.allow("plugin:X");
    }
    CHECK_FALSE(PluginLoadGuard(f.dir).isSkipped("plugin:X"));
}

TEST_CASE("PluginLoadGuard: every plugin skipped since the last alert stays unreported until one is shown", "[plugin][guard]")
{
    ContentRig f;
    { PluginLoadGuard g(f.dir); g.begin("plugin:A"); }
    { PluginLoadGuard g(f.dir); g.begin("plugin:B"); } // died again before the alert
    {
        PluginLoadGuard g(f.dir);
        CHECK(g.unreported() == juce::StringArray { "plugin:A", "plugin:B" });
        g.reported();
        CHECK(g.unreported().isEmpty());
    }
    PluginLoadGuard g(f.dir);
    CHECK(g.unreported().isEmpty());
    CHECK(g.isSkipped("plugin:A"));
    CHECK(g.isSkipped("plugin:B"));
}

TEST_CASE("writeWhole: a failed flush keeps the old file and leaves no temp file", "[plugin][guard][persistence]")
{
    ContentRig f;
    const auto file = f.dir.getChildFile("current.xml");
    REQUIRE(writeWhole(file, "old", 3));
    failFsync = true;
    const bool written = writeWhole(file, "new!", 4);
    failFsync = false;
    CHECK_FALSE(written);
    CHECK(file.loadFileAsString() == "old");
    CHECK(f.dir.getNumberOfChildFiles(juce::File::findFiles) == 1);
}

TEST_CASE("PluginLoadGuard: a type id with line breaks survives the files", "[plugin][guard]")
{
    ContentRig f;
    const juce::String id = "plugin:Fake-Two\r\nLines %0A-1-2";
    { PluginLoadGuard g(f.dir); g.begin(id); }
    for (int launch = 0; launch < 3; ++launch)
    {
        PluginLoadGuard g(f.dir);
        CHECK(g.isSkipped(id));
        CHECK(g.unreported() == juce::StringArray { id });
    }
    PluginLoadGuard(f.dir).allow(id);
    CHECK_FALSE(PluginLoadGuard(f.dir).isSkipped(id));
}

TEST_CASE("PluginLoadGuard: allow wins over a marker left because the list could not be saved", "[plugin][guard]")
{
    ContentRig f;
    leaveUnfinishedLoad(f.dir);
    const auto blocker = f.dir.getChildFile("plugins-skipped.txt");
    REQUIRE(blocker.getChildFile("in-the-way").create().wasOk());
    {
        PluginLoadGuard g(f.dir);
        g.allow(badId);
        CHECK_FALSE(marker(f.dir).exists());
    }
    REQUIRE(blocker.deleteRecursively());
    CHECK_FALSE(PluginLoadGuard(f.dir).isSkipped(badId));
}

TEST_CASE("PluginLoadGuard: only skipped plugins are announced", "[plugin][guard]")
{
    ContentRig f;
    REQUIRE(f.dir.getChildFile("plugins-unreported.txt").replaceWithText("plugin:stale\njunk"));
    CHECK(PluginLoadGuard(f.dir).unreported().isEmpty());
}

TEST_CASE("PluginLoadGuard: a nested load keeps the outer plugin's marker", "[plugin][guard]")
{
    ContentRig f;
    PluginLoadGuard g(f.dir);
    g.begin("plugin:outer");
    g.begin("plugin:inner");
    CHECK(marker(f.dir).loadFileAsString() == "plugin:inner");
    g.end();
    CHECK(marker(f.dir).loadFileAsString() == "plugin:outer");
    g.end();
    CHECK_FALSE(marker(f.dir).exists());
}

TEST_CASE("PluginLoadGuard: the marker stays while the skip list cannot be saved", "[plugin][guard]")
{
    ContentRig f;
    leaveUnfinishedLoad(f.dir);
    REQUIRE(f.dir.getChildFile("plugins-skipped.txt/in-the-way").create().wasOk());
    {
        PluginLoadGuard g(f.dir);
        CHECK(g.isSkipped(badId));
        CHECK(marker(f.dir).loadFileAsString() == badId);
        g.begin("plugin:ok"); g.end();
        CHECK(marker(f.dir).loadFileAsString() == badId);
        CHECK(PluginLoadGuard(f.dir).unreported() == juce::StringArray { badId });
        g.allow(badId);
        g.begin("plugin:ok"); g.end();
        CHECK(marker(f.dir).loadFileAsString() != "plugin:ok");
    }
}

TEST_CASE("PluginLoadGuard: a data folder that cannot be written does not stop a load", "[plugin][guard]")
{
    ContentRig f;
    const auto notADir = f.dir.getChildFile("file");
    REQUIRE(notADir.create().wasOk());
    Host h(f, notADir);
    h.load();
    CHECK(h.calls == "create,state,prepare");
    CHECK(dynamic_cast<PluginNode*>(h.bad()) != nullptr);
}

TEST_CASE("Plugin fallback: create, state and prepare each run with the plugin named in the marker", "[plugin][guard]")
{
    ContentRig f;
    Host h(f);
    h.extra = [&](const juce::String&) { CHECK(marker(f.dir).loadFileAsString() == badId); };
    h.load();
    CHECK(h.calls == "create,state,prepare");
    CHECK_FALSE(marker(f.dir).exists());
    f.rig.e.prepare(48000.0, 64); // the second prepare, when audio starts
    CHECK(h.calls == "create,state,prepare,prepare");
    CHECK_FALSE(marker(f.dir).exists());
}

TEST_CASE("Skipped plugin: placeholder keeps the saved node", "[plugin][guard]")
{
    ContentRig f;
    leaveUnfinishedLoad(f.dir);
    Host h(f);
    h.load();
    CHECK(h.calls.isEmpty());
    auto* ph = dynamic_cast<PlaceholderNode*>(h.bad());
    REQUIRE(ph != nullptr);
    CHECK(ph->isBypassed());
    CHECK(ph->reason() == "MicChain closed while this plugin was loading.");
    f.store.saveCurrent(toValueTree(f.c));
    const auto node = f.store.loadCurrent().getChildWithName("Chain").getChild(1);
    CHECK(node["typeId"].toString() == badId);
    CHECK((bool) node["bypassed"]);
    CHECK(node.getChild(0).isEquivalentTo(savedState()));
}

TEST_CASE("Plugin fallback: a plugin that fails without a crash is not skipped", "[plugin][guard]")
{
    ContentRig f;
    Host h(f);
    h.format->fails = true;
    h.load();
    CHECK(dynamic_cast<PlaceholderNode*>(h.bad()) != nullptr);
    CHECK_FALSE(marker(f.dir).exists());
    CHECK_FALSE(h.guard->isSkipped(badId));
}

TEST_CASE("Try again loads a skipped plugin in place with its state", "[plugin][guard][ui]")
{
    ContentRig f;
    leaveUnfinishedLoad(f.dir);
    Host h(f);
    h.load();
    auto& w = f.build();
    w.onRetryPlugin = [&](const juce::String& type) { h.guard->allow(type); };
    const auto id = f.c.entryId(1);
    w.select(id);
    CHECK(w.inspector.messageText().contains("MicChain closed while this plugin was loading."));
    REQUIRE(w.inspector.retryButton().getParentComponent() == &w.inspector);
    CHECK(w.inspector.getLocalBounds().contains(w.inspector.retryButton().getBounds()));
    CHECK_FALSE(w.inspector.retryButton().getBounds().isEmpty());
    auto* tile = w.canvas.nodeTile(1);
    checkTileNames(*tile, "Missing: Bad");
    w.inspector.retryButton().onClick();
    CHECK(h.calls == "create,state,prepare");
    CHECK(f.c.entryId(1) == id);
    REQUIRE(dynamic_cast<PluginNode*>(h.bad()) != nullptr);
    CHECK(h.bad()->isBypassed());
    CHECK(w.inspector.retryButton().getParentComponent() == nullptr);
    CHECK(w.canvas.nodeTile(1) == tile);
    CHECK(tile->isSelected());
    CHECK_FALSE(tile->isMissing());
    checkTileNames(*tile, "Bad");
    CHECK(tile->getTooltip().isEmpty());
    CHECK(w.inspector.titleText() == "MicChain: Bad");
    REQUIRE(w.editors.window(id) != nullptr);
    CHECK(w.editors.window(id)->getName() == "Bad");
}

TEST_CASE("A tile's name follows a plugin that stops or starts loading (#137)", "[plugin][guard][ui]")
{
    ContentRig f;
    Host h(f);
    h.load();
    auto& w = f.build();
    const auto id = f.c.entryId(1);
    w.select(id);
    auto* tile = w.canvas.tileForEntry(id);
    checkTileNames(*tile, "Bad");
    REQUIRE(w.editors.isOpen(id));

    h.format->fails = true;
    f.c.insert(0, "gain"); // creates every plugin again
    CHECK(w.canvas.tileForEntry(id) == tile);
    CHECK(tile->isSelected());
    CHECK(tile->isMissing());
    checkTileNames(*tile, "Missing: Bad");
    CHECK(tile->getTooltip() == "nope");
    CHECK_FALSE(w.editors.isOpen(id));

    w.select(id);
    w.inspector.retryButton().onClick(); // fails again
    CHECK(w.canvas.tileForEntry(id) == tile);
    CHECK(tile->isMissing());
    checkTileNames(*tile, "Missing: Bad");
    CHECK(w.inspector.titleText() == "MicChain: Missing: Bad");

    w.select(ChainController::invalidId);
    h.format->fails = false;
    f.c.insert(0, "gain");
    CHECK(w.canvas.tileForEntry(id) == tile);
    CHECK_FALSE(tile->isSelected());
    CHECK_FALSE(tile->isMissing());
    checkTileNames(*tile, "Bad");
    CHECK(tile->getTooltip().isEmpty());
}

TEST_CASE("The settings screen follows a selected plugin that stops or starts loading (#152)", "[plugin][guard][ui]")
{
    ContentRig f;
    Host h(f);
    h.load();
    auto& w = f.build();
    const auto id = f.c.entryId(1);
    w.select(id);
    auto& retry = w.inspector.retryButton();
    REQUIRE(w.inspector.titleText() == "MicChain: Bad");

    h.format->fails = true;
    f.c.insert(0, "gain"); // creates every plugin again
    CHECK(w.inspector.titleText() == "MicChain: Missing: Bad");
    CHECK(w.inspector.messageText().contains("nope"));
    REQUIRE(retry.getParentComponent() == &w.inspector);
    CHECK_FALSE(retry.getBounds().isEmpty());

    h.format->fails = false;
    f.c.insert(0, "gain");
    CHECK(w.inspector.titleText() == "MicChain: Bad");
    CHECK(w.inspector.messageText().startsWith("External plugin."));
    CHECK(retry.getParentComponent() == nullptr);
    CHECK_FALSE(w.editors.isOpen(id));
}

TEST_CASE("The settings screen is right when the chain is edited while the selected plugin loads (#152)", "[plugin][guard][ui]")
{
    ContentRig f;
    Host h(f);
    h.format->fails = true;
    h.load();
    auto& w = f.build();
    const auto id = f.c.entryId(1);
    w.select(id);
    std::function<void()> edit;
    h.extra = [&](const juce::String& stage) { if (stage == "prepare") if (auto once = std::exchange(edit, nullptr)) once(); };
    h.format->fails = false;
    bool shownInside = false;
    SECTION("a chain change, and the edit makes the plugin fail")
    {
        edit = [&] { h.format->fails = true; f.c.insert(0, "gain"); shownInside = w.inspector.titleText() == "MicChain: Missing: Bad"; };
        f.c.insert(0, "gain");
        CHECK(shownInside);
        CHECK_FALSE(w.editors.isOpen(id));
    }
    SECTION("a chain change, and the edit removes the plugin")
    {
        edit = [&] { f.c.remove(id); };
        f.c.insert(0, "gain");
    }
    SECTION("Try again, and the edit adds a node")
    {
        edit = [&] { f.c.insert(0, "gain"); shownInside = w.inspector.retryButton().getParentComponent() == &w.inspector; };
        w.inspector.retryButton().onClick();
        CHECK(shownInside); // the screen waits for the end of the retry
        CHECK(w.editors.isOpen(id));
    }
    SECTION("Try again, and the edit removes the plugin")
    {
        edit = [&] { f.c.remove(id); };
        w.inspector.retryButton().onClick();
    }
    CHECK(edit == nullptr);
    const auto selected = w.canvas.selectedEntry();
    if (auto* tile = w.canvas.tileForEntry(selected))
    {
        CHECK(w.inspector.titleText() == "MicChain: " + tile->getDisplayName());
        CHECK((w.inspector.retryButton().getParentComponent() == &w.inspector) == tile->isMissing());
    }
    else CHECK_FALSE(w.inspector.isVisible());
}

TEST_CASE("The settings screen is right when the selected plugin fails while its editor is created (#152)", "[plugin][guard][ui]")
{
    struct WithEditor : Fake
    {
        std::function<void()> creating;
        explicit WithEditor(std::function<void()> f) : Fake("Ed"), creating(std::move(f)) {}
        bool hasEditor() const override { return true; }
        juce::AudioProcessorEditor* createEditor() override { creating(); return new juce::GenericAudioProcessorEditor(*this); }
    };
    ContentRig f;
    bool fails = false;
    f.r.registerNode("plugin:ed", "Ed", [&]() -> std::unique_ptr<NodeBase>
    {
        if (fails) return std::make_unique<PlaceholderNode>("plugin:ed", "nope", "Ed");
        return std::make_unique<PluginNode>(std::make_unique<WithEditor>([&] { fails = true; f.c.insert(0, "gain"); }), desc("Ed", "Acme"));
    });
    const auto id = f.c.insert(0, "plugin:ed");
    auto& w = f.build();
    w.select(id);
    REQUIRE(fails);
    CHECK(w.canvas.tileForEntry(id)->isMissing());
    CHECK(w.inspector.titleText() == "MicChain: Missing: Ed");
    CHECK(w.inspector.messageText().contains("nope"));
    CHECK(w.inspector.retryButton().getParentComponent() == &w.inspector);
    CHECK_FALSE(w.editors.isOpen(id));
}

TEST_CASE("A move that makes a plugin fail or load announces its new name (#137)", "[plugin][guard][ui]")
{
    ContentRig f;
    Host h(f);
    h.load();
    auto& w = f.build();
    juce::StringArray said;
    w.canvas.announce = [&](const juce::String& s) { said.add(s); };
    const auto id = f.c.entryId(1);
    h.format->fails = true;
    CHECK(w.canvas.moveBy(id, -1));
    CHECK_FALSE(w.canvas.moveBy(id, -1));
    h.format->fails = false;
    CHECK(w.canvas.moveBy(id, 1));
    CHECK(said == juce::StringArray { "Missing: Bad moved to position 1 of 2", "Missing: Bad is already first", "Bad moved to position 2 of 2" });
}

TEST_CASE("NodeTile: the buttons of a node with an empty name keep their screen reader names (#137)", "[plugin][ui]")
{
    NodeTile t(5, "", nullptr);
    checkTileNames(t, "");
}

TEST_CASE("The tooltip of a tile with a long name follows the name (#137)", "[plugin][ui]")
{
    ContentRig f;
    const juce::String name = "A plugin with a name that is much too long for its tile";
    bool fails = true;
    f.r.registerNode("plugin:long", name, [&]() -> std::unique_ptr<NodeBase>
    {
        if (fails) return std::make_unique<PlaceholderNode>("plugin:long", "Not found", name);
        return std::make_unique<PluginNode>(std::make_unique<Fake>(name), desc(name, "Acme"));
    });
    const auto id = f.c.insert(0, "plugin:long");
    auto& w = f.build();
    auto* tile = w.canvas.tileForEntry(id);
    CHECK(tile->getTooltip() == "Not found");
    fails = false;
    f.c.insert(0, "gain");
    REQUIRE(w.canvas.tileForEntry(id) == tile);
    CHECK(tile->getDisplayName() == name);
    CHECK(tile->getTooltip() == name);
}

TEST_CASE("A skipped plugin added again shows its name and how to load it", "[plugin][guard][ui]")
{
    ContentRig f;
    leaveUnfinishedLoad(f.dir); // it died while being added, so no chain holds it
    Host h(f);
    auto& w = f.build();
    w.appendNode(badId);
    CHECK(w.canvas.nodeTile(0)->getDisplayName() == "Missing: Bad");
    CHECK(w.inspector.titleText() == "MicChain: Missing: Bad");
    CHECK(w.inspector.messageText() == "This plugin could not be loaded.\nMicChain closed while this plugin was loading.\n"
                                       "Click Try again to load it, or remove this node. Its saved state is kept.");
}

TEST_CASE("The alert names every unreported plugin and fits a plugin with no tile", "[plugin][guard][ui]")
{
    ContentRig f;
    auto& w = f.build();
    juce::String shown;
    w.showError = [&](const juce::String& m) { shown = m; };
    w.reportUnfinishedLoad({ "One" });
    CHECK(shown.startsWith("MicChain closed while loading the plugin \"One\", so it is now skipped."));
    CHECK(shown.contains("If it has no tile, add it again from + Add Chain first."));
    w.reportUnfinishedLoad({ "One", "Two" });
    CHECK(shown.startsWith("MicChain closed while loading the plugins \"One\", \"Two\", so they are now skipped."));
    CHECK(shown.contains("Try again"));
}

// Hidden: run by the test below in a process of its own, which dies inside the plugin. SIGKILL leaves no macOS crash report.
TEST_CASE("PluginLoadGuard crash child", "[.crashchild]")
{
    const char* dir = std::getenv("MICCHAIN_CRASH_DIR");
    const char* stage = std::getenv("MICCHAIN_CRASH_STAGE");
    if (dir == nullptr || stage == nullptr) return;
    ContentRig f;
    Host h(f, juce::File(juce::String::fromUTF8(dir)));
    int prepares = 0;
    h.extra = [&](const juce::String& s)
    {
        if (s == "prepare") ++prepares;
        if ((s == stage && prepares < 2) || (juce::String(stage) == "prepare2" && prepares == 2))
        {
            f.dir.deleteRecursively(); // this process' own fixture dir
            std::raise(SIGKILL);
        }
    };
    h.load();
    f.rig.e.prepare(48000.0, 64);
}

TEST_CASE("A process that dies inside a plugin skips it at the next launch", "[plugin][guard]")
{
    for (const char* stage : { "create", "state", "prepare", "prepare2" })
    {
        INFO(stage);
        ContentRig f;
        setenv("MICCHAIN_CRASH_DIR", f.dir.getFullPathName().toRawUTF8(), 1);
        setenv("MICCHAIN_CRASH_STAGE", stage, 1);
        juce::ChildProcess child;
        const auto self = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
        REQUIRE(child.start(juce::StringArray { self, "PluginLoadGuard crash child" }));
        child.readAllProcessOutput();
        CHECK(child.waitForProcessToFinish(30000));
        unsetenv("MICCHAIN_CRASH_DIR");
        unsetenv("MICCHAIN_CRASH_STAGE");
        CHECK(marker(f.dir).loadFileAsString() == badId);

        Host h(f);
        h.load();
        CHECK(h.guard->unreported().contains(badId));
        CHECK(h.calls.isEmpty());
        CHECK(dynamic_cast<PlaceholderNode*>(h.bad()) != nullptr);
    }
}
