#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "ChainHarness.h"
#include "engine/PlaceholderNode.h"
#include "nodes/BuiltInNodes.h"
#include "ui/NodeCanvas.h"
#include "ui/PluginEditorWindow.h"
#include "ui/PluginScanJob.h"
#include "ContentFixture.h"
using namespace micchain;
using namespace micchain::test;

namespace
{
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

TEST_CASE("buildPluginMenuModel: plugins without a manufacturer are grouped under \"Other\"", "[plugin][ui]")
{
    juce::KnownPluginList l;
    l.addType(desc("Anon", "")); l.addType(desc("Verb", "Acme"));
    auto m = buildPluginMenuModel(l);
    REQUIRE(m.size() == 2);
    CHECK(m[0].manufacturer == "Acme");
    CHECK(m[1].manufacturer == "Other");
    CHECK(m[1].entries[0].label == "Anon");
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
    // missing tile: Enabled is disabled, Remove and Edit still work, meters stay empty
    CHECK_FALSE(t->bypassButton().isEnabled());
    CHECK(canvas.nodeTile(0)->bypassButton().isEnabled());
    CHECK(t->bypassButton().getMouseCursor() == juce::MouseCursor::NormalCursor); // disabled: no hand
    CHECK(t->removeButton().getMouseCursor() == juce::MouseCursor::PointingHandCursor);
    CHECK(t->removeButton().isEnabled());
    CHECK(t->editButton().isEnabled());
    t->updateMeters();
    CHECK(t->inputLevel() == 0.f);
    int opened = 0;
    canvas.onOpen = [&](ChainController::EntryId) { ++opened; };
    t->editButton().onClick();
    CHECK(opened == 1);
    t->removeButton().onClick();
    CHECK(c.size() == 1);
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

TEST_CASE("PluginScanJob: a helper that cannot run is reported and the saved list is left alone", "[plugin][ui][scan]")
{
    juce::TemporaryFile xml(".xml");
    juce::KnownPluginList list;
    PluginScanner scanner(juce::File("/nonexistent"), 1000);
    scanner.setCandidateProvider([] { return std::vector<ScanCandidate>{ { "Fake", "a" } }; });
    PluginScanJob job(list, scanner, xml.getFile());
    REQUIRE(job.start());
    const auto end = juce::Time::getMillisecondCounter() + 5000;
    while (job.isScanning() && juce::Time::getMillisecondCounter() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    REQUIRE_FALSE(job.isScanning());
    CHECK(job.status() == "The plugin scanner could not start. Reinstall MicChain, then scan again.");
    CHECK_FALSE(xml.getFile().exists());
}

TEST_CASE("PluginScanJob: a list that cannot be saved is reported, and the plugins stay usable", "[plugin][ui][scan]")
{
    juce::TemporaryFile xml(".xml");
    juce::KnownPluginList list;
    PluginScanner scanner({}, 1000);
    scanner.setCandidateProvider([] { return std::vector<ScanCandidate>{ { "Fake", "a" } }; });
    scanner.setRunner([](const juce::String&, const juce::String& id) { return ScanResult { ScanResult::Status::Ok, { desc(id, "Acme") } }; });
    PluginScanJob job(list, scanner, xml.getFile());
    juce::StringArray errors;
    job.onError = [&](const juce::String& e) { errors.add(e); CHECK_FALSE(job.isScanning()); };
    auto scan = [&]
    {
        REQUIRE(job.start());
        const auto end = juce::Time::getMillisecondCounter() + 5000;
        while (job.isScanning() && juce::Time::getMillisecondCounter() < end)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
        REQUIRE_FALSE(job.isScanning());
    };
    const auto tmp = xml.getFile().getSiblingFile(xml.getFile().getFileName() + ".tmp"); // blocks the save
    REQUIRE(tmp.getChildFile("x").create().wasOk());
    scan();
    CHECK(list.getNumTypes() == 1);
    CHECK(job.status() == "Found 1 plugins, 0 failed. The list could not be saved.");
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].contains(xml.getFile().getParentDirectory().getFullPathName()));
    CHECK(errors[0].contains("until you quit MicChain"));
    REQUIRE(tmp.deleteRecursively());
    scan();
    CHECK(job.status() == "Found 1 plugins, 0 failed");
    CHECK(errors.size() == 1);
    CHECK(xml.getFile().existsAsFile());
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

TEST_CASE("Plugin tile: opens the editor window and shows the external-plugin message; clicking again re-raises it", "[plugin][ui]")
{
    ContentRig f;
    const auto type = f.addPlugin("AUFilter", "Apple");
    const auto pid = f.c.insert(0, type);
    auto& w = f.build();
    auto* tile = w.canvas.tileForEntry(pid);
    REQUIRE(tile != nullptr);
    tile->editButton().onClick();
    CHECK(w.canvas.selectedEntry() == pid);
    CHECK(w.screen == MainWindow::Screen::node);
    CHECK(w.editors.isOpen(pid));
    CHECK(w.inspector.titleText() == "MicChain: AUFilter");
    CHECK(w.inspector.messageText() == "External plugin. Plugin's setting will open in new window.");
    CHECK(w.inspector.node() == nullptr); // no parameter rows
    w.editors.window(pid)->closeButtonPressed();
    CHECK_FALSE(w.editors.isOpen(pid));
    tile->editButton().onClick();          // selected tile clicked again: the window comes back
    CHECK(w.editors.isOpen(pid));
    CHECK(w.editors.numOpen() == 1);
}

TEST_CASE("Node tile without an editor window (editors.open false) falls back to the parameter screen", "[plugin][ui]")
{
    // PluginEditorManager::open() is false for anything that is not a live hosted plugin; the body then shows the params (§4.4).
    ContentRig f;
    const auto gid = f.c.insert(0, "gain");
    auto& w = f.build();
    w.canvas.tileForEntry(gid)->editButton().onClick();
    CHECK_FALSE(w.editors.isOpen(gid));
    CHECK(w.inspector.shownEntry() == gid);
    CHECK(w.inspector.control("gain") != nullptr);
    CHECK(w.inspector.messageText().isEmpty());
}

TEST_CASE("Missing plugin tile shows the missing-plugin screen with the reason", "[plugin][ui]")
{
    ContentRig f;
    juce::AudioPluginFormatManager formats;
    f.r.setFallback(makePluginFallback(f.known, formats));
    juce::ValueTree s("Plugin");
    s.setProperty("description", "<PLUGIN name=\"Gone\"/>", nullptr);
    f.c.loadEntries({ { "plugin:AudioUnit-nosuch-deadbeef-appl", false, s } });
    auto& w = f.build();
    auto* ph = dynamic_cast<PlaceholderNode*>(f.c.liveNode(f.c.entryId(0)));
    REQUIRE(ph != nullptr);
    w.canvas.nodeTile(0)->editButton().onClick();
    CHECK(w.inspector.titleText() == "MicChain: Missing: Gone");
    CHECK(w.inspector.messageText().contains(ph->reason()));
    CHECK(w.inspector.messageText().startsWith("This plugin could not be loaded."));
    CHECK(w.editors.numOpen() == 0);
}

namespace
{
// A plugin whose editor's destructor first runs `onClose` once, as a message loop in there would.
struct ClosingFake : Fake
{
    struct Editor : juce::AudioProcessorEditor
    {
        explicit Editor(ClosingFake& p) : juce::AudioProcessorEditor(p), owner(p) { setSize(200, 100); }
        ~Editor() override
        {
            if (auto f = std::exchange(owner.onClose, nullptr)) f();
            owner.name << "!"; // touches the plugin after the loop
            processor.editorBeingDeleted(this);
        }
        ClosingFake& owner;
    };
    std::function<void()>& onClose;
    explicit ClosingFake(std::function<void()>& f) : Fake("Closing"), onClose(f) {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new Editor(*this); }
};
}

TEST_CASE("Plugin editor: chain edited while an editor is destroyed", "[plugin][ui][reentrant]")
{
    std::function<void()> onClose; // before f: its editors use it when they die
    ContentRig f;
    const auto d = desc("Closing", "Acme");
    f.r.registerNode(typeOf(d), "Closing", [&] { return std::make_unique<PluginNode>(std::make_unique<ClosingFake>(onClose), d); });
    const auto gain = f.c.insert(0, "gain");
    const auto a = f.c.insert(1, typeOf(d)), b = f.c.insert(2, typeOf(d));
    auto& ed = f.build().editors;
    REQUIRE(ed.open(a));
    REQUIRE(ed.open(b));
    f.rig.e.collectGarbage();
    // The edit, then the app's garbage collection timer.
    const auto during = [&](std::function<void()> edit) { onClose = [&f, edit] { edit(); f.rig.e.collectGarbage(); }; };
    SECTION("chain moved, plugin removed") { during([&] { f.c.remove(a); }); f.c.move(gain, 2); CHECK_FALSE(ed.isOpen(a)); CHECK(ed.isOpen(b)); }
    SECTION("chain moved, the other plugin removed") { during([&] { f.c.remove(b); }); f.c.move(gain, 2); CHECK(ed.isOpen(a)); CHECK_FALSE(ed.isOpen(b)); }
    SECTION("chain moved, window closed") { during([&] { ed.close(a); }); f.c.move(gain, 2); CHECK_FALSE(ed.isOpen(a)); CHECK(ed.isOpen(b)); }
    SECTION("chain moved, chain edited") { during([&] { f.c.insert(0, "eq"); }); f.c.move(gain, 2); CHECK(ed.numOpen() == 2); }
    SECTION("window closed, plugin removed") { during([&] { f.c.remove(a); }); ed.window(a)->closeButtonPressed(); CHECK_FALSE(ed.isOpen(a)); CHECK(ed.isOpen(b)); }
    SECTION("window closed, chain edited") { during([&] { f.c.insert(0, "eq"); }); ed.window(a)->closeButtonPressed(); CHECK_FALSE(ed.isOpen(a)); CHECK(ed.isOpen(b)); }
    SECTION("window closed, opened again") { during([&] { CHECK(ed.open(a)); }); ed.window(a)->closeButtonPressed(); CHECK(ed.numOpen() == 2); }
    CHECK(onClose == nullptr);
    f.rig.e.collectGarbage();
    f.c.insert(0, "gate"); // the next change releases whatever the windows still hold
    for (auto id : { a, b })
        if (auto* w = ed.window(id))
        {
            auto* live = static_cast<PluginNode*>(f.c.liveNode(id))->plugin();
            CHECK(w->boundProcessor() == live);
            REQUIRE(w->editor() != nullptr);
            CHECK(w->editor()->getAudioProcessor() == live);
            CHECK(dynamic_cast<juce::GenericAudioProcessorEditor*>(w->editor()) == nullptr); // the plugin's own editor
        }
}

TEST_CASE("Plugin editor: chain edited while the manager closes its windows on the way out", "[plugin][ui][reentrant]")
{
    std::function<void()> onClose;
    ContentRig f;
    const auto d = desc("Closing", "Acme");
    f.r.registerNode(typeOf(d), "Closing", [&] { return std::make_unique<PluginNode>(std::make_unique<ClosingFake>(onClose), d); });
    const auto a = f.c.insert(0, typeOf(d)), b = f.c.insert(1, typeOf(d));
    auto ed = std::make_unique<PluginEditorManager>(f.c, false);
    REQUIRE(ed->open(a));
    REQUIRE(ed->open(b));
    onClose = [&] { f.c.insert(0, "gain"); f.rig.e.collectGarbage(); };
    ed.reset(); // the other window's editor and plugin must outlive the edit
    CHECK(onClose == nullptr);
}

namespace
{
// Plugin UI code that runs when the editor is put into its window (a real plugin attaches its native view then).
struct AttachFake : Fake
{
    struct Editor : juce::AudioProcessorEditor
    {
        explicit Editor(AttachFake& p) : juce::AudioProcessorEditor(p), owner(p) { setSize(p.width, 100); }
        ~Editor() override { processor.editorBeingDeleted(this); }
        void parentHierarchyChanged() override
        {
            auto* hook = getParentComponent() != nullptr ? &owner.onAttach : owner.onDetach;
            if (hook == nullptr) return;
            if (auto f = std::exchange(*hook, nullptr)) { f(); owner.name << "!" << getWidth(); } // touches both after the loop
        }
        AttachFake& owner;
    };
    std::function<void()>& onAttach;
    std::function<void()>* onDetach = nullptr; // run when the editor is taken out of its window
    int width = 200;
    explicit AttachFake(std::function<void()>& f) : Fake("Attach"), onAttach(f) {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new Editor(*this); }
};
}
TEST_CASE("Plugin editor: window closed or chain edited while the editor is put into its window", "[plugin][ui][reentrant]")
{
    std::function<void()> on;
    ContentRig f;
    const int width = GENERATE(200, 20000); // the larger one is put into a viewport first
    const auto d = desc("Attach", "Acme");
    f.r.registerNode(typeOf(d), "Attach", [&] { auto p = std::make_unique<AttachFake>(on); p->width = width; return std::make_unique<PluginNode>(std::move(p), d); });
    const auto gain = f.c.insert(0, "gain");
    const auto a = f.c.insert(1, typeOf(d));
    auto& ed = f.build().editors;
    const auto during = [&](std::function<void()> edit) { on = [&f, edit] { edit(); f.rig.e.collectGarbage(); }; };
    SECTION("open, moved") { during([&] { f.c.move(gain, 1); }); ed.open(a); CHECK(ed.isOpen(a)); }
    SECTION("open, removed") { during([&] { f.c.remove(a); }); ed.open(a); CHECK_FALSE(ed.isOpen(a)); }
    SECTION("open, closed") { during([&] { ed.close(a); }); ed.open(a); CHECK_FALSE(ed.isOpen(a)); }
    SECTION("open, closed and opened again") { during([&] { ed.close(a); CHECK(ed.open(a)); }); ed.open(a); CHECK(ed.isOpen(a)); }
    CHECK(on == nullptr);
    f.rig.e.collectGarbage();
    const auto showsLivePlugin = [&]
    {
        auto* w = ed.window(a);
        auto* live = static_cast<PluginNode*>(f.c.liveNode(a))->plugin();
        return w->boundProcessor() == live && w->editor() != nullptr && w->editor()->getAudioProcessor() == live
            && dynamic_cast<juce::GenericAudioProcessorEditor*>(w->editor()) == nullptr; // the plugin's own editor
    };
    if (ed.isOpen(a)) CHECK(showsLivePlugin());
    f.c.insert(0, "gate"); // the next change releases whatever the window still holds
    if (ed.isOpen(a)) CHECK(showsLivePlugin());
}

TEST_CASE("Plugin editor: chain edited while an editor is taken out of its window", "[plugin][ui][reentrant]")
{
    std::function<void()> on, out;
    ContentRig f;
    const auto d = desc("Attach", "Acme");
    f.r.registerNode(typeOf(d), "Attach", [&] { auto p = std::make_unique<AttachFake>(on); p->onDetach = &out; return std::make_unique<PluginNode>(std::move(p), d); });
    const auto gain = f.c.insert(0, "gain");
    const auto a = f.c.insert(1, typeOf(d));
    auto& ed = f.build().editors;
    REQUIRE(ed.open(a));
    const auto during = [&](std::function<void()> edit) { out = [&f, edit] { edit(); f.rig.e.collectGarbage(); }; };
    SECTION("chain moved again") { during([&] { f.c.move(gain, 0); }); f.c.move(gain, 1); CHECK(ed.isOpen(a)); }
    SECTION("plugin removed") { during([&] { f.c.remove(a); }); f.c.move(gain, 1); CHECK_FALSE(ed.isOpen(a)); }
    SECTION("window closed") { during([&] { ed.close(a); }); f.c.move(gain, 1); CHECK_FALSE(ed.isOpen(a)); }
    CHECK(out == nullptr);
    f.rig.e.collectGarbage();
    f.c.insert(0, "gate");
    if (auto* w = ed.window(a))
    {
        auto* live = static_cast<PluginNode*>(f.c.liveNode(a))->plugin();
        CHECK(w->boundProcessor() == live);
        REQUIRE(w->editor() != nullptr);
        CHECK(w->editor()->getAudioProcessor() == live);
    }
}
