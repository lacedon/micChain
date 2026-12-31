#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <map>
#include "ChainHarness.h"
#include "engine/PlaceholderNode.h"
#include "nodes/BuiltInNodes.h"
#include "ui/NodeCanvas.h"
#include "ui/PluginEditorWindow.h"
#include "ui/PluginScanJob.h"
#include "ContentFixture.h"
#include "PumpUntil.h"
#if JUCE_MAC
#include <CoreFoundation/CoreFoundation.h>
#include <objc/message.h>
#include <objc/runtime.h>
#endif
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

namespace
{
using Steps = std::map<juce::String, std::function<void()>>;
// A plugin whose UI code runs a one-off action at a named step, as a message loop in there would. Like a JUCE-built VST3
// it refuses a second editor while one is alive; its editors leave unregistering to the host.
struct StepFake : Fake
{
    struct Editor : juce::AudioProcessorEditor
    {
        explicit Editor(StepFake& p) : juce::AudioProcessorEditor(p), owner(p) { ++owner.views; ++owner.alive; setSize(p.width, 100); ready = true; }
        ~Editor() override { at("dtor"); --owner.views; --owner.alive; }
        void at(const char* step)
        {
            if (ready && owner.run(step)) owner.name << "!" << getWidth(); // touches both after the loop
        }
        void visibilityChanged() override { if (isVisible()) at("visible"); }
        void resized() override { at("resized"); }
        void parentHierarchyChanged() override
        {
            if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) at(w->isVisible() ? "shown" : "attach");
            else { at("detach"); setSize(100, 100); } // so that laying it out again calls resized()
        }
        StepFake& owner;
        bool ready = false;
    };
    Steps& steps;
    int& alive;
    int views = 0, width;
    bool creating = false;
    StepFake(Steps& s, int& n, int w) : Fake("Step"), steps(s), alive(n), width(w) {}
    bool run(const char* step)
    {
        auto it = steps.find(step);
        if (it == steps.end()) return false;
        const auto f = std::move(it->second);
        steps.erase(it);
        f();
        return true;
    }
    bool hasEditor() const override { return views == 0 || getActiveEditor() != nullptr; }
    juce::AudioProcessorEditor* createEditor() override
    {
        if (views > 0) return nullptr;
        CHECK_FALSE(creating); // real plugins crash when createEditor() is entered again
        const juce::ScopedValueSetter<bool> now(creating, true);
        run("create");
        name << "!";
        return new Editor(*this);
    }
};

// Entries a and b are StepFakes; only a's run the steps.
struct StepRig
{
    Steps steps, none;
    int alive = 0, width = 200;
    NodeRegistry r = [] { NodeRegistry x; registerBuiltInNodes(x); return x; }();
    Rig rig { 1.f };
    ChainController c { rig.e, r };
    ChainController::EntryId gain, a, b;
    PluginEditorManager ed;
    explicit StepRig(int w = 200, bool show = false) : width(w), ed(c, show)
    {
        const auto add = [this](const char* name, Steps& s)
        {
            const auto d = desc(name, "Acme");
            r.registerNode(typeOf(d), name, [this, &s, d] { return std::make_unique<PluginNode>(std::make_unique<StepFake>(s, alive, width), d); });
            return c.insert(c.size(), typeOf(d));
        };
        gain = c.insert(0, "gain");
        a = add("A", steps);
        b = add("B", none);
    }
    ~StepRig() { steps.clear(); }
    void on(const juce::String& step, std::function<void()> f) { steps[step] = [this, f] { f(); rig.e.collectGarbage(); }; }
    void move() { c.move(gain, c.indexOf(gain) == 0 ? 2 : 0); }
    void act(const juce::String& what)
    {
        if (what == "move") move();
        else if (what == "remove") c.remove(a);
        else if (what == "close") ed.close(a);
        else if (what == "reopen") { ed.close(a); ed.open(a); }
        else if (what == "move and reopen") { move(); ed.close(a); ed.open(a); } // the editor whose code runs is an old one
        else if (what == "reopen other") { ed.close(b); ed.open(b); }
    }
    // Every open window shows the editor of the plugin that is in the chain, and the plugin knows which one that is.
    int check(ChainController::EntryId id, bool genericOk)
    {
        auto* w = ed.window(id);
        auto* n = dynamic_cast<PluginNode*>(c.liveNode(id));
        if (n == nullptr) { CHECK(w == nullptr); return 0; }
        auto* live = n->plugin();
        if (w == nullptr) { CHECK(live->getActiveEditor() == nullptr); return 0; }
        CHECK(w->boundProcessor() == live);
        CHECK(w->editor() != nullptr);
        if (w->editor() == nullptr) return 0;
        CHECK(w->editor()->getAudioProcessor() == live);
        const bool generic = dynamic_cast<juce::GenericAudioProcessorEditor*>(w->editor()) != nullptr;
        if (!genericOk) CHECK_FALSE(generic);
        CHECK(live->getActiveEditor() == (generic ? nullptr : w->editor()));
        return generic ? 0 : 1;
    }
};
}

TEST_CASE("Plugin editor: every editor step against every action one and two loops deep", "[plugin][ui][reentrant]")
{
    const juce::StringArray outers { "open", "move", "close" }, steps { "create", "attach", "resized", "visible", "detach", "dtor" },
                            actions { "move", "remove", "close", "reopen", "move and reopen", "reopen other" };
    const auto run = [](int width, const juce::String& outer, const juce::String& step, const juce::String& action,
                        const juce::String& step2, const juce::String& action2)
    {
        const juce::ScopedAutoReleasePool pool; // each case makes and drops native window peers
        CAPTURE(width, outer, step, action, step2, action2);
        StepRig f(width);
        REQUIRE(f.ed.open(f.b));
        if (outer != "open") REQUIRE(f.ed.open(f.a));
        bool fired = false;
        f.on(step, [&]
        {
            fired = true;
            if (action2.isNotEmpty()) f.on(step2, [&] { f.act(action2); });
            f.act(action);
        });
        if (outer == "open") f.ed.open(f.a); else if (outer == "move") f.move(); else f.ed.close(f.a);
        f.steps.clear();
        f.rig.e.collectGarbage();
        // shortcut: reopened while its own editor code runs, a plugin may only get the generic editor.
        const bool genericA = action == "reopen" || (action == "move and reopen" && step2 == "attach" && action2 == "close");
        if (action2.isEmpty())
        {
            bool aOpen = outer != "close";
            if (fired && (action == "remove" || action == "close")) aOpen = false;
            if (fired && action == "reopen") aOpen = step != "create"; // open() does nothing inside createEditor()
            if (fired && action == "move and reopen") aOpen = true;
            CHECK(f.ed.isOpen(f.a) == aOpen);
            CHECK(f.ed.isOpen(f.b));
        }
        auto shown = f.check(f.a, genericA) + f.check(f.b, false);
        CHECK(f.alive == shown);
        f.c.insert(0, "gate");
        f.rig.e.collectGarbage();
        shown = f.check(f.a, genericA) + f.check(f.b, false);
        CHECK(f.alive == shown);
    };
    for (auto& outer : outers)
        for (auto& step : steps)
            for (auto& action : actions)
            {
                for (int width : { 200, 20000 }) run(width, outer, step, action, {}, {}); // the larger one goes into a viewport
                if (outer == "move")
                    for (auto& step2 : steps)
                        for (auto action2 : { "move", "close" })
                            run(200, outer, step, action, step2, action2);
            }
}

TEST_CASE("Plugin editor: a window closed inside a loop is hidden at once", "[plugin][ui][reentrant]")
{
    StepRig f;
    REQUIRE(f.ed.open(f.a));
    auto* w = f.ed.window(f.a);
    w->removeFromDesktop(); // "visible" without putting anything on the screen
    w->setVisible(true);
    bool ran = false;
    f.on("create", [&] { ran = true; f.ed.close(f.a); CHECK_FALSE(w->isVisible()); });
    f.move();
    CHECK(ran);
}

namespace
{
// What a plugin may throw: a C++ exception or, on macOS from its own view, an NSException.
void pluginThrows([[maybe_unused]] bool objc)
{
   #if JUCE_MAC
    using Raise = void (*)(Class, SEL, CFStringRef, CFStringRef);
    if (objc) reinterpret_cast<Raise>(objc_msgSend)(objc_lookUpClass("NSException"), sel_registerName("raise:format:"), CFSTR("plugin"), CFSTR("plugin"));
   #endif
    throw std::runtime_error("plugin");
}
}

TEST_CASE("Plugin editor: an editor that throws while it is opened leaves no window and opening again retries", "[plugin][ui][reentrant]")
{
    const juce::String step = GENERATE("create", "visible", "attach");
    const int width = GENERATE(200, 20000); // the larger one goes into a viewport
    const bool objc = GENERATE(false, true);
    CAPTURE(step, width, objc);
    StepRig f(width);
    REQUIRE(f.ed.open(f.b));
    f.on(step, [objc] { pluginThrows(objc); });
    bool opened = true;
    REQUIRE_NOTHROW(opened = f.ed.open(f.a));
    CHECK(f.steps.empty()); // it was thrown
    CHECK_FALSE(opened);
    CHECK_FALSE(f.ed.isOpen(f.a));
    CHECK(f.check(f.a, false) == 0); // the plugin does not keep the deleted editor as its active one
    CHECK(f.check(f.b, false) == 1);
    CHECK(f.alive == 1);
    CHECK(f.ed.open(f.a)); // the same plugin instance
    CHECK(f.check(f.a, false) == 1);
}

TEST_CASE("Plugin editor: an editor that throws during a chain change does not stop the change", "[plugin][ui][reentrant]")
{
    struct Told : juce::ChangeListener
    {
        void changeListenerCallback(juce::ChangeBroadcaster*) override { ++n; }
        int n = 0;
    } told;
    const juce::String step = GENERATE("create", "visible", "attach", "detach");
    const int width = GENERATE(200, 20000);
    const bool objc = GENERATE(false, true);
    CAPTURE(step, width, objc);
    StepRig f(width);
    f.c.addChangeListener(&told);
    REQUIRE(f.ed.open(f.a));
    REQUIRE(f.ed.open(f.b));
    f.on(step, [objc] { pluginThrows(objc); });
    REQUIRE_NOTHROW(f.move());
    CHECK(f.steps.empty()); // it was thrown
    CHECK(told.n == 1);
    CHECK_FALSE(f.c.isChanging());
    CHECK(f.c.indexOf(f.gain) == 2);
    f.rig.e.collectGarbage();
    const bool open = step == "detach"; // only the old editor failed: the new one is fine
    CHECK(f.ed.isOpen(f.a) == open);
    CHECK(f.check(f.a, false) == (open ? 1 : 0));
    CHECK(f.check(f.b, false) == 1);
    CHECK(f.alive == (open ? 2 : 1));
    f.rig.blocks(100);
    CHECK_THAT(f.rig.out1.back(), Catch::Matchers::WithinAbs(1.0, 1e-3));
    CHECK(f.ed.open(f.a)); // the same plugin instance
    CHECK(f.check(f.a, false) == 1);
    REQUIRE_NOTHROW(f.move());
    CHECK(f.check(f.a, false) + f.check(f.b, false) == 2);
    f.c.removeChangeListener(&told);
}

TEST_CASE("Plugin editor: an editor that throws every time is tried once per attempt", "[plugin][ui][reentrant]")
{
    const juce::String step = GENERATE("create", "visible", "attach", "detach");
    CAPTURE(step);
    StepRig f;
    REQUIRE(f.ed.open(f.a));
    REQUIRE(f.ed.open(f.b));
    int thrown = 0;
    std::function<void()> always = [&] { ++thrown; f.steps[step] = always; throw std::runtime_error("plugin"); };
    f.steps[step] = always;
    REQUIRE_NOTHROW(f.move());
    CHECK(thrown == 1);
    REQUIRE_NOTHROW(f.move());
    const bool old = step == "detach"; // the window stays open and its next editor throws too
    CHECK(thrown == (old ? 2 : 1));
    REQUIRE_NOTHROW(f.ed.close(f.a));
    CHECK(thrown == (old ? 3 : 1));
    for (int i = 1; i < 3; ++i)
    {
        CHECK(f.ed.open(f.a) == old);
        if (!old) CHECK(thrown == 1 + i);
        f.ed.close(f.a);
    }
    f.rig.e.collectGarbage();
    CHECK_FALSE(f.ed.isOpen(f.a));
    CHECK(f.check(f.b, false) == 1);
    CHECK(f.alive == 1);
    if (old) f.ed.open(f.a); // closed by the manager's destructor
}

// The exception is that of the outer editor: a window that shows another one by then must stay.
TEST_CASE("Plugin editor: an editor that throws after its loop closed or edited something", "[plugin][ui][reentrant]")
{
    const juce::String outer = GENERATE("open", "move", "close"), step = GENERATE("create", "visible", "attach", "detach"),
                       action = GENERATE("move", "remove", "close", "reopen", "move and reopen", "reopen other");
    const int width = GENERATE(200, 20000);
    CAPTURE(outer, step, action, width);
    StepRig f(width);
    REQUIRE(f.ed.open(f.b));
    if (outer != "open") REQUIRE(f.ed.open(f.a));
    bool fired = false, inside = false;
    f.on(step, [&] { fired = true; f.act(action); inside = f.ed.isOpen(f.a); throw std::runtime_error("plugin"); });
    if (outer == "open") REQUIRE_NOTHROW(f.ed.open(f.a));
    else if (outer == "move") REQUIRE_NOTHROW(f.move());
    else REQUIRE_NOTHROW(f.ed.close(f.a));
    f.steps.clear();
    f.rig.e.collectGarbage();
    CHECK_FALSE(f.c.isChanging());
    if (fired && action != "reopen other") CHECK(f.ed.isOpen(f.a) == inside);
    CHECK(f.ed.isOpen(f.b));
    CHECK(f.alive == f.check(f.a, true) + f.check(f.b, false));
    f.c.insert(0, "gate");
    f.rig.e.collectGarbage();
    CHECK(f.alive == f.check(f.a, true) + f.check(f.b, false));
}

TEST_CASE("Plugin editor: an exception while open() shows the window leaves no window", "[plugin][ui][reentrant]")
{
    struct Thrower : juce::ComponentListener // centreWithSize() moves the window before it is visible: nothing gets on the screen
    {
        void componentMovedOrResized(juce::Component& w, bool wasMoved, bool) override
        {
            if (!wasMoved) return; // bind() only resizes it
            w.removeComponentListener(this);
            thrown = true;
            before();
            throw std::runtime_error("plugin");
        }
        std::function<void()> before;
        bool thrown = false;
    } thrower;
    const bool reopened = GENERATE(false, true); // in a loop before the exception: that window is fine and stays
    CAPTURE(reopened);
    StepRig f(200, true);
    thrower.before = [&]
    {
        if (!reopened) return;
        f.ed.close(f.a);
        f.move(); // a new plugin: the old one refuses a second editor while its first one is alive
        bool hidden = false;
        f.on("create", [&] { f.ed.window(f.a)->removeFromDesktop(); hidden = true; }); // "shown" without putting anything on the screen
        CHECK(f.ed.open(f.a));
        CHECK(hidden);
    };
    f.on("attach", [&] { f.ed.window(f.a)->setAlpha(0.f); f.ed.window(f.a)->addComponentListener(&thrower); });
    bool opened = !reopened;
    REQUIRE_NOTHROW(opened = f.ed.open(f.a));
    CHECK(thrower.thrown);
    CHECK(opened == reopened);
    CHECK(f.ed.isOpen(f.a) == reopened);
    CHECK(f.check(f.a, false) == (reopened ? 1 : 0));
    CHECK(f.alive == (reopened ? 1 : 0));
}

TEST_CASE("Content: a plugin editor that throws while a preset loads: chain, tiles and marked preset agree", "[plugin][ui][window]")
{
    Steps steps;
    int alive = 0;
    const bool objc = GENERATE(false, true);
    ContentRig f;
    const auto d = desc("Step", "Acme");
    f.r.registerNode(typeOf(d), "Step", [&] { return std::make_unique<PluginNode>(std::make_unique<StepFake>(steps, alive, 200), d); });
    auto& w = f.build();
    f.c.insert(0, "gate");
    w.prepareSave()("New");
    const auto a = f.c.insert(0, typeOf(d));
    w.prepareSave()("Old");
    REQUIRE(w.current == "Old");
    const auto agree = [&]
    {
        CHECK_FALSE(f.c.isChanging());
        f.rig.e.collectGarbage();
        REQUIRE(w.canvas.numNodeTiles() == f.c.size());
        for (int i = 0; i < f.c.size(); ++i)
        {
            CHECK(w.canvas.tileForEntry(f.c.entryId(i)) == w.canvas.nodeTile(i));
            w.canvas.nodeTile(i)->updateMeters(); // reads its node
        }
    };
    REQUIRE(w.editors.open(a));
    steps["detach"] = [objc] { pluginThrows(objc); };
    juce::String problem;
    REQUIRE_NOTHROW(problem = w.loadPreset("New"));
    CHECK(steps.empty()); // it was thrown
    CHECK(problem.isEmpty());
    CHECK(w.current == "New");
    CHECK(f.c.size() == 1);
    CHECK(w.editors.numOpen() == 0);
    CHECK(alive == 0);
    agree();

    steps["create"] = [objc] { pluginThrows(objc); };
    REQUIRE_NOTHROW(w.appendNode(typeOf(d))); // selects the new node, which opens its window
    CHECK(steps.empty());
    CHECK(f.c.size() == 2);
    CHECK(w.editors.numOpen() == 0);
    agree();
}

TEST_CASE("Plugin editor: chain edited and window closed in loops while open() shows the window", "[plugin][ui][reentrant]")
{
    // Really shown, so transparent and moved off screen (macOS keeps a strip on it). centreWithSize() moves the window:
    // the chain edit re-binds it there, and setVisible() then runs the new editor's code.
    struct Mover : juce::ComponentListener
    {
        std::function<void()> moved;
        void componentMovedOrResized(juce::Component& w, bool wasMoved, bool) override
        {
            if (!wasMoved) return;
            w.removeComponentListener(this);
            w.setTopLeftPosition(-20000, 100);
            moved();
        }
    } mover;
    StepRig f(200, true);
    bool closed = false;
    mover.moved = [&]
    {
        f.on("shown", [&]
        {
            closed = true;
            CHECK(f.ed.window(f.a)->getAlpha() == 0.f);
            CHECK_FALSE(juce::Process::isForegroundProcess()); // no focus taken from the user
            f.ed.close(f.a);
            CHECK(f.alive == 2); // the replaced editor and the one whose code is running
        });
        f.move();
        f.rig.e.collectGarbage();
    };
    f.on("attach", [&]
    {
        f.ed.window(f.a)->setAlpha(0.f);
        f.ed.window(f.a)->addComponentListener(&mover);
    });
    CHECK(f.ed.open(f.a));
    CHECK(closed);
    CHECK_FALSE(f.ed.isOpen(f.a));
    CHECK(f.alive == 0);
}

TEST_CASE("Plugin editor: plugin removed while a click on its tile creates its editor", "[plugin][ui][reentrant]")
{
    Steps steps;
    int alive = 0;
    ContentRig f;
    const auto d = desc("Step", "Acme");
    f.r.registerNode(typeOf(d), "Step", [&] { return std::make_unique<PluginNode>(std::make_unique<StepFake>(steps, alive, 200), d); });
    const auto a = f.c.insert(0, typeOf(d));
    auto& content = f.build();
    bool ran = false;
    steps["create"] = [&] { ran = true; f.c.remove(a); f.rig.e.collectGarbage(); };
    // The tile body, not its Edit button: the tile is destroyed inside its own mouseUp().
    juce::Component& t = *content.canvas.tileForEntry(a);
    const juce::Point<float> p { 100.f, 10.f };
    const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), p, {}, 0.f, 0.f, 0.f, 0.f, 0.f, &t, &t, {}, p, {}, 1, false);
    t.mouseDown(e);
    t.mouseUp(e);
    CHECK(ran);
    CHECK(content.editors.numOpen() == 0);
}

TEST_CASE("Plugin editor: opened again while its editor is being created", "[plugin][ui][reentrant]")
{
    StepRig f;
    bool ran = false;
    f.on("create", [&] { ran = true; CHECK(f.ed.open(f.a)); });
    CHECK(f.ed.open(f.a));
    CHECK(ran);
    CHECK(f.ed.numOpen() == 1);
    CHECK(f.check(f.a, false) == 1);
}

TEST_CASE("Plugin editor: plugin removed while a drop of its tile re-creates its editor", "[plugin][ui][reentrant]")
{
    Steps steps;
    int alive = 0;
    ContentRig f;
    const auto d = desc("Step", "Acme");
    f.r.registerNode(typeOf(d), "Step", [&] { return std::make_unique<PluginNode>(std::make_unique<StepFake>(steps, alive, 200), d); });
    f.c.insert(0, "gain");
    const auto a = f.c.insert(1, typeOf(d));
    auto& content = f.build();
    REQUIRE(content.editors.open(a));
    bool ran = false;
    steps["create"] = [&] { ran = true; f.c.remove(a); f.rig.e.collectGarbage(); };
    // Dragged by its handle to the top: the tile is destroyed inside its own onDropped.
    juce::Component& t = *content.canvas.tileForEntry(a);
    const juce::Point<float> from { 5.f, 10.f }, to { 5.f, 10.f - (float) t.getY() };
    const auto event = [&](juce::Point<float> p, bool dragged)
    {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), p, {}, 0.f, 0.f, 0.f, 0.f, 0.f, &t, &t, {}, from, {}, 1, dragged);
    };
    t.mouseDown(event(from, false));
    t.mouseDrag(event(to, true));
    t.mouseUp(event(to, true));
    CHECK(ran);
    CHECK(content.editors.numOpen() == 0);
}

namespace
{
struct SizedPlugin : Fake
{
    bool resizable;
    explicit SizedPlugin(bool r) : Fake("Sized"), resizable(r) {}
    struct Ed : juce::AudioProcessorEditor
    {
        Ed(juce::AudioProcessor& p, bool r) : AudioProcessorEditor(p) { setResizable(r, false); setSize(200, 100); }
    };
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new Ed(*this, resizable); }
};
struct CountingWindow : PluginEditorWindow
{
    using PluginEditorWindow::PluginEditorWindow;
    mutable int recreations = 0; // JUCE asks for the style flags each time it recreates the desktop window
    int getDesktopWindowStyleFlags() const override { ++recreations; return PluginEditorWindow::getDesktopWindowStyleFlags(); }
};
}

TEST_CASE("Plugin editor: a re-bind does not recreate the window, which would front it and take the focus", "[plugin][ui][reentrant]")
{
    PluginNode fixed(std::make_unique<SizedPlugin>(false), desc("Sized", "T"));
    PluginNode same(std::make_unique<SizedPlugin>(false), desc("Sized", "T"));
    PluginNode resizable(std::make_unique<SizedPlugin>(true), desc("Sized", "T"));
    CountingWindow w("Sized", [] {}); // on the desktop, never made visible
    REQUIRE(w.isOnDesktop());
    CountingWindow first("Sized", [] {});
    first.bind(resizable);
    CHECK(first.isResizable()); // a first opening does take the editor's resizability
    first.release();
    w.bind(fixed);
    CHECK_FALSE(w.isResizable());
    w.recreations = 0;
    for (auto* n : { &same, &resizable })
    {
        w.release();
        w.bind(*n);
        CHECK(w.recreations == 0);
        CHECK_FALSE(w.isVisible());
    }
    w.release();
}

namespace
{
// A plugin whose editor runs `onResize` once in resized(), as a message loop in there would.
struct ResizeFake : Fake
{
    struct Editor : juce::AudioProcessorEditor
    {
        explicit Editor(ResizeFake& p) : juce::AudioProcessorEditor(p), owner(p) { setResizable(true, false); setSize(200, 100); }
        ~Editor() override { processor.editorBeingDeleted(this); }
        void resized() override
        {
            if (auto f = std::exchange(owner.onResize, nullptr)) { f(); owner.name << "!" << getWidth(); } // touches both after the loop
        }
        ResizeFake& owner;
    };
    std::function<void()>& onResize;
    explicit ResizeFake(std::function<void()>& f) : Fake("Resize"), onResize(f) {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new Editor(*this); }
};
}
TEST_CASE("Plugin editor: window closed or chain edited while the window is resized", "[plugin][ui][reentrant]")
{
    std::function<void()> on;
    ContentRig f;
    const auto d = desc("Resize", "Acme");
    f.r.registerNode(typeOf(d), "Resize", [&] { return std::make_unique<PluginNode>(std::make_unique<ResizeFake>(on), d); });
    const auto gain = f.c.insert(0, "gain");
    const auto a = f.c.insert(1, typeOf(d));
    auto& ed = f.build().editors;
    REQUIRE(ed.open(a));
    f.rig.e.collectGarbage();
    const juce::Component::SafePointer<juce::Component> w(ed.window(a)), old(ed.window(a)->editor());
    const bool system = GENERATE(false, true); // resized by MicChain or JUCE, or by the system
    const auto resizeDuring = [&](std::function<void()> edit)
    {
        on = [&f, edit] { edit(); f.rig.e.collectGarbage(); };
        if (!system) { w->setSize(300, 200); return; }
        w->addToDesktop(ed.window(a)->getDesktopWindowStyleFlags()); // it is never shown
        w->getPeer()->setBounds({ 100, 100, 300, 200 }, false);
    };
    SECTION("closed") { resizeDuring([&] { ed.close(a); }); CHECK_FALSE(ed.isOpen(a)); CHECK(w != nullptr); }
    SECTION("removed") { resizeDuring([&] { f.c.remove(a); }); CHECK_FALSE(ed.isOpen(a)); CHECK(w != nullptr); }
    SECTION("moved") { resizeDuring([&] { f.c.move(gain, 1); }); CHECK(ed.isOpen(a)); }
    SECTION("quit before the message loop runs")
    {
        resizeDuring([&] { ed.close(a); });
        f.content.reset(); // destroys the manager
        CHECK(w == nullptr);
        CHECK(old == nullptr);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        return;
    }
    CHECK(on == nullptr);
    f.rig.e.collectGarbage();
    CHECK(old != nullptr); // JUCE and the system may still use it
    CHECK(pumpUntil([&] { return old == nullptr; }));
    f.rig.e.collectGarbage();
    if (auto* win = ed.window(a))
    {
        auto* live = static_cast<PluginNode*>(f.c.liveNode(a))->plugin();
        CHECK(win->boundProcessor() == live);
        REQUIRE(win->editor() != nullptr);
        CHECK(win->editor()->getAudioProcessor() == live);
    }
}
