#include <catch2/catch_test_macros.hpp>
#include "ChainHarness.h"
#include "engine/PlaceholderNode.h"
#include "nodes/BuiltInNodes.h"
#include "ui/NodeCanvas.h"
#include "ui/PluginEditorWindow.h"
#include "ui/PluginScanJob.h"
using namespace micchain;
using namespace micchain::test;

namespace
{
// Editor-less fake plugin -> PluginEditorWindow must fall back to GenericAudioProcessorEditor.
struct Fake : juce::AudioPluginInstance
{
    Fake() : juce::AudioPluginInstance(BusesProperties().withInput("In", juce::AudioChannelSet::mono(), true).withOutput("Out", juce::AudioChannelSet::mono(), true)) {}
    void fillInPluginDescription(juce::PluginDescription& d) const override { d.name = "Fake"; d.pluginFormatName = "Fake"; d.fileOrIdentifier = "fake"; d.uniqueId = d.deprecatedUid = 7; }
    const juce::String getName() const override { return "Fake"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 0; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
};

juce::PluginDescription desc(const juce::String& name, const juce::String& maker, bool instrument = false, int ins = 1)
{
    juce::PluginDescription d;
    d.name = name; d.manufacturerName = maker; d.pluginFormatName = "Fake"; d.fileOrIdentifier = name;
    d.uniqueId = d.deprecatedUid = name.hashCode(); d.isInstrument = instrument; d.numInputChannels = ins; d.numOutputChannels = 1;
    return d;
}
juce::String typeOf(const juce::PluginDescription& d) { return "plugin:" + d.createIdentifierString(); }

const juce::PopupMenu::Item* findItem(const juce::PopupMenu& m, const juce::String& text, std::vector<juce::PopupMenu::Item>& store)
{
    store.clear();
    for (juce::PopupMenu::MenuItemIterator it(m); it.next();) store.push_back(it.getItem());
    for (auto& i : store) if (i.text == text) return &i;
    return nullptr;
}

struct FakeRig
{
    NodeRegistry r = [] { NodeRegistry x; registerBuiltInNodes(x); return x; }();
    Rig rig { 1.f };
    ChainController c { rig.e, r };
    juce::PluginDescription d = desc("Fake", "Acme");
    FakeRig()
    {
        r.registerNode(typeOf(d), "Fake", [this] { auto p = std::make_unique<Fake>(); return std::make_unique<PluginNode>(std::move(p), d); });
    }
};
}

TEST_CASE("buildPluginMenuModel: usable effects only, grouped by manufacturer, sorted", "[plugin][ui]")
{
    juce::KnownPluginList l;
    l.addType(desc("Zed", "Beta")); l.addType(desc("Alpha", "Beta")); l.addType(desc("Verb", "Acme"));
    l.addType(desc("Synth", "Acme", true)); l.addType(desc("NoIn", "Acme", false, 0));
    auto m = buildPluginMenuModel(l);
    REQUIRE(m.size() == 2);
    CHECK(m[0].manufacturer == "Acme");
    REQUIRE(m[0].entries.size() == 1);
    CHECK(m[0].entries[0].label == "Verb");
    CHECK(m[0].entries[0].typeId == typeOf(desc("Verb", "Acme")));
    CHECK(m[1].manufacturer == "Beta");
    REQUIRE(m[1].entries.size() == 2);
    CHECK(m[1].entries[0].label == "Alpha");
    CHECK(m[1].entries[1].label == "Zed");
    CHECK(buildPluginMenuModel(juce::KnownPluginList()).empty());
}

TEST_CASE("NodeCanvas add menu: built-ins kept, Plugins submenu grouped by manufacturer with ids from pluginMenuBase", "[plugin][ui]")
{
    FakeRig f;
    juce::KnownPluginList l; l.addType(desc("Verb", "Acme")); l.addType(desc("Alpha", "Beta"));
    NodeCanvas canvas(f.c, f.r);
    std::vector<juce::PopupMenu::Item> s;
    {
        auto m = canvas.buildAddMenu();
        CHECK(findItem(m, "Gain", s) != nullptr);       // no known list -> no Plugins submenu
        CHECK(findItem(m, "Plugins", s) == nullptr);
    }
    canvas.setKnownPlugins(&l);
    auto m = canvas.buildAddMenu();
    CHECK(findItem(m, "Gain", s) != nullptr);
    auto* plugins = findItem(m, "Plugins", s);
    REQUIRE(plugins != nullptr);
    REQUIRE(plugins->subMenu != nullptr);
    std::vector<juce::PopupMenu::Item> s2, s3;
    auto* acme = findItem(*plugins->subMenu, "Acme", s2);
    REQUIRE(acme != nullptr);
    REQUIRE(acme->subMenu != nullptr);
    auto* verb = findItem(*acme->subMenu, "Verb", s3);
    REQUIRE(verb != nullptr);
    CHECK(verb->itemID >= NodeCanvas::pluginMenuBase);
    CHECK(findItem(*plugins->subMenu, "Beta", s2) != nullptr);
}

TEST_CASE("NodeCanvas::insertFromMenu: plugin menu id inserts plugin:<identifier>; built-ins and bad ids still work", "[plugin][ui]")
{
    FakeRig f;
    juce::KnownPluginList l; auto d = desc("Verb", "Acme"); l.addType(d);
    f.r.registerNode(typeOf(d), "Verb", [d] { return std::make_unique<PluginNode>(std::make_unique<Fake>(), d); });
    NodeCanvas canvas(f.c, f.r);
    canvas.setKnownPlugins(&l);
    canvas.insertFromMenu(0, NodeCanvas::pluginMenuBase); // first (only) flattened entry
    REQUIRE(f.c.size() == 1);
    CHECK(f.c.typeId(0) == typeOf(d));
    canvas.insertFromMenu(0, NodeCanvas::pluginMenuBase + 5); // out of range
    CHECK(f.c.size() == 1);
    canvas.insertFromMenu(1, 1);                              // built-in id 1
    CHECK(f.c.size() == 2);
}

TEST_CASE("NodeTile: plugin tile shows the plugin name", "[plugin][ui]")
{
    FakeRig f;
    f.r.registerNode(typeOf(f.d), "", [&] { return std::make_unique<PluginNode>(std::make_unique<Fake>(), f.d); }); // registry has no display name
    f.c.insert(0, typeOf(f.d));
    NodeCanvas canvas(f.c, f.r);
    REQUIRE(canvas.numNodeTiles() == 1);
    CHECK(canvas.nodeTile(0)->getDisplayName() == "Fake");
    CHECK_FALSE(canvas.nodeTile(0)->isMissing());
}

TEST_CASE("NodeTile: placeholder shows 'Missing: <name>', is marked missing and tooltip = reason", "[plugin][ui]")
{
    NodeRegistry r; registerBuiltInNodes(r);
    juce::AudioPluginFormatManager formats; juce::KnownPluginList list;
    r.setFallback(makePluginFallback(list, formats));
    Rig rig { 1.f }; ChainController c { rig.e, r };
    juce::ValueTree s("Plugin");
    s.setProperty("description", "<PLUGIN name=\"Gone\"/>", nullptr);
    c.loadEntries({ { "gain", false, {} }, { "plugin:AudioUnit-nosuch-deadbeef-appl", false, s } });
    NodeCanvas canvas(c, r);
    auto* ph = dynamic_cast<PlaceholderNode*>(c.liveNode(c.entryId(1)));
    REQUIRE(ph != nullptr);
    REQUIRE(ph->reason().isNotEmpty());
    auto* t = canvas.nodeTile(1);
    CHECK(t->getDisplayName() == "Missing: Gone");
    CHECK(t->isMissing());
    CHECK(t->getTooltip() == ph->reason());
    CHECK_FALSE(canvas.nodeTile(0)->isMissing());
}

TEST_CASE("PluginEditorManager: editor-less plugin gets a generic editor; one window per entry; built-ins get none", "[plugin][ui]")
{
    FakeRig f;
    auto pid = f.c.insert(0, typeOf(f.d));
    auto gid = f.c.insert(0, "gain");
    PluginEditorManager m(f.c, false);
    CHECK_FALSE(m.open(gid));
    CHECK(m.numOpen() == 0);
    CHECK_FALSE(m.open(12345));
    REQUIRE(m.open(pid));
    CHECK(m.isOpen(pid));
    auto* w = m.window(pid);
    REQUIRE(w != nullptr);
    CHECK(dynamic_cast<juce::GenericAudioProcessorEditor*>(w->editor()) != nullptr);
    CHECK(w->boundProcessor() == static_cast<PluginNode*>(f.c.liveNode(pid))->plugin());
    CHECK(m.open(pid));                // reopen -> same window
    CHECK(m.window(pid) == w);
    CHECK(m.numOpen() == 1);
}

TEST_CASE("PluginEditorManager: rebuild re-binds to the new live plugin; removal closes the window", "[plugin][ui]")
{
    FakeRig f;
    auto pid = f.c.insert(0, typeOf(f.d));
    PluginEditorManager m(f.c, false);
    REQUIRE(m.open(pid));
    auto* before = static_cast<PluginNode*>(f.c.liveNode(pid))->plugin();
    f.c.insert(0, "gain"); // structural change: plugin re-instantiated (synchronous change notification)
    auto* after = static_cast<PluginNode*>(f.c.liveNode(pid))->plugin();
    REQUIRE(after != before);
    REQUIRE(m.isOpen(pid));
    CHECK(m.window(pid)->boundProcessor() == after);
    CHECK(dynamic_cast<juce::GenericAudioProcessorEditor*>(m.window(pid)->editor()) != nullptr);
    f.c.remove(pid);
    CHECK_FALSE(m.isOpen(pid));
    CHECK(m.numOpen() == 0);
}

TEST_CASE("PluginEditorManager: the window close button closes it", "[plugin][ui]")
{
    FakeRig f;
    auto pid = f.c.insert(0, typeOf(f.d));
    PluginEditorManager m(f.c, false);
    REQUIRE(m.open(pid));
    m.window(pid)->closeButtonPressed();
    CHECK_FALSE(m.isOpen(pid));
}

TEST_CASE("PluginScanJob: background scan updates the list, saves plugins.xml and reports status", "[plugin][ui][scan]")
{
    juce::TemporaryFile xml(".xml");
    juce::KnownPluginList list;
    PluginScanner scanner({}, 1000);
    scanner.setCandidateProvider([] { return std::vector<ScanCandidate>{ { "Fake", "a" }, { "Fake", "b" }, { "Fake", "bad" } }; });
    scanner.setRunner([](const juce::String&, const juce::String& id)
    {
        ScanResult r;
        if (id == "bad") return r; // Crashed
        r.status = ScanResult::Status::Ok; r.types.push_back(desc(id, "Acme"));
        return r;
    });
    PluginScanJob job(list, scanner, xml.getFile());
    std::vector<juce::String> statuses;
    job.onStatus = [&](const juce::String& s) { statuses.push_back(s); };
    REQUIRE(job.start());
    CHECK(job.isScanning());
    CHECK_FALSE(job.start()); // already running
    REQUIRE_FALSE(statuses.empty());
    CHECK(statuses.front().startsWith(juce::String::fromUTF8("Scanning\xe2\x80\xa6")));
    const auto end = juce::Time::getMillisecondCounter() + 5000;
    while (job.isScanning() && juce::Time::getMillisecondCounter() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    REQUIRE_FALSE(job.isScanning());
    CHECK(list.getNumTypes() == 2);
    CHECK(job.status() == "Found 2 plugins, 1 failed");
    CHECK(statuses.back() == job.status());
    juce::KnownPluginList reloaded;
    CHECK(loadKnownPlugins(reloaded, xml.getFile()));
    CHECK(reloaded.getNumTypes() == 2);
}

TEST_CASE("clampEditorBounds: fits -> unchanged; larger -> clamped to the area and needs a viewport", "[plugin][ui]")
{
    const juce::Rectangle<int> area(0, 0, 1000, 700);
    auto a = clampEditorBounds({ 400, 300 }, area);
    CHECK(a.size == juce::Point<int>(400, 300)); CHECK_FALSE(a.needsViewport);
    auto b = clampEditorBounds({ 1000, 700 }, area);
    CHECK(b.size == juce::Point<int>(1000, 700)); CHECK_FALSE(b.needsViewport);
    auto c = clampEditorBounds({ 400, 2000 }, area);
    CHECK(c.size == juce::Point<int>(400, 700)); CHECK(c.needsViewport);
    auto d = clampEditorBounds({ 3000, 2000 }, area);
    CHECK(d.size == juce::Point<int>(1000, 700)); CHECK(d.needsViewport);
}

TEST_CASE("PluginEditorWindow: generic editor window height is sane", "[plugin][ui]")
{
    FakeRig f;
    auto pid = f.c.insert(0, typeOf(f.d));
    PluginEditorManager m(f.c, false);
    REQUIRE(m.open(pid));
    CHECK(m.window(pid)->getHeight() <= juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea.getHeight());
}
