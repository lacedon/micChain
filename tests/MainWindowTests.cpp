#include <sys/stat.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "ContentFixture.h"
#include "FileSizeLimit.h"
#include "nodes/GainNode.h"
#include "ui/MicChainLookAndFeel.h"
#include "persistence/AutoSaver.h"
#include "persistence/PresetFile.h"
using namespace micchain;
using namespace micchain::test;

TEST_CASE("Content: removing the selected node goes Home with the inspector cleared", "[ui][window]")
{
    ContentRig f;
    f.c.insert(0, "gain");
    const auto comp = f.c.insert(1, "compressor");
    auto& w = f.build();
    w.select(comp);
    REQUIRE(w.screen == MainWindow::Screen::node);
    REQUIRE(w.inspector.control("threshold") != nullptr);

    f.c.remove(comp);
    CHECK(w.canvas.selectedEntry() == ChainController::invalidId);
    CHECK(w.screen == MainWindow::Screen::home);
    CHECK_FALSE(w.inspector.isVisible());
    CHECK(w.inspector.node() == nullptr);
    CHECK(w.inspector.shownEntry() == ChainController::invalidId);
    CHECK(w.inspector.control("threshold") == nullptr); // rows (and their parameter attachments) are gone
    CHECK(w.inspector.titleText().isEmpty());
    f.c.insert(1, "gate"); // a later rebuild must not re-bind the inspector to anything
    CHECK(w.screen == MainWindow::Screen::home);
    CHECK(w.inspector.node() == nullptr);
}

TEST_CASE("Content: Processing checkbox and R fire onRawCompareChanged(!processing); the model's rawCompare syncs the checkbox", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    std::vector<bool> raw;
    w.header.onRawCompareChanged = [&](bool r) { raw.push_back(r); };
    auto& box = w.canvas.processingToggle;
    REQUIRE(box.getToggleState());

    box.setToggleState(false, juce::dontSendNotification); // a user click
    box.onClick();
    CHECK(raw == std::vector<bool> { true });
    CHECK(w.canvas.handleShortcut(juce::KeyPress('r', {}, 'r')));
    CHECK(raw == std::vector<bool> { true, false });
    CHECK(box.getToggleState());

    HeaderBar::Model m;
    m.rawCompare = true;
    w.header.pollModel = [&] { w.setModel(m); return m; };
    w.header.refresh();
    CHECK_FALSE(box.getToggleState());
    CHECK(box.getButtonText() == "Processing is off (raw mic)");
    m.rawCompare = false;
    w.header.refresh();
    CHECK(box.getToggleState());
    CHECK(raw.size() == 2); // model sync never fires
}

TEST_CASE("Content: the mute checkbox fires onMutedChanged and follows the model (#20)", "[ui][window]")
{
    ContentRig f;
    f.c.insert(0, "compressor");
    auto& w = f.build();
    std::vector<bool> asked;
    w.header.onMutedChanged = [&](bool on) { asked.push_back(on); };
    auto& box = w.muteToggle;
    CHECK_FALSE(box.getToggleState());
    CHECK(box.getButtonText() == "Mute microphone");
    CHECK(box.getTooltip().contains("Settings > Mute Shortcut"));

    box.setToggleState(true, juce::dontSendNotification); // a user click
    box.onClick();
    CHECK(asked == std::vector<bool> { true });

    HeaderBar::Model m;
    m.muted = true;
    w.header.pollModel = [&] { w.setModel(m); return m; };
    box.setToggleState(false, juce::dontSendNotification);
    w.header.refresh();
    CHECK(box.getToggleState());
    CHECK(box.getButtonText() == "Microphone is muted");
    m.muted = false;
    w.header.refresh();
    CHECK_FALSE(box.getToggleState());
    CHECK(box.getButtonText() == "Mute microphone");
    CHECK(asked.size() == 1); // model sync never fires

    w.setUpdate("Downloading update... 100%", false);
    w.setSize(826, 560);
    for (auto id : { NodeCanvas::sourceEntryId, f.c.entryId(0), NodeCanvas::sinkEntryId, NodeCanvas::addChainEntryId, micchain::ChainController::invalidId })
    {
        w.select(id);
        CHECK(box.isVisible());
        CHECK(w.getComponentAt(box.getBounds().getCentre()) == &box); // nothing covers it
        CHECK(box.getX() >= MainWindow::Content::sidebarW);
        CHECK(box.getBottom() <= w.getHeight());
        CHECK(box.getY() >= w.getHeight() - MainWindow::Content::versionStripH); // below the body screens
        CHECK_FALSE(box.getBounds().intersects(w.version.getBounds()));
    }
}

TEST_CASE("Content: the mute checkbox has no colour highlight and is readable in both themes (#20, #119)", "[ui][window]")
{
    const auto contrast = [](juce::Colour a, juce::Colour b) // WCAG 2
    {
        const auto luminance = [](juce::Colour c)
        {
            const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
            return 0.2126f * lin(c.getFloatRed()) + 0.7152f * lin(c.getFloatGreen()) + 0.0722f * lin(c.getFloatBlue());
        };
        const float x = luminance(a) + 0.05f, y = luminance(b) + 0.05f;
        return std::max(x, y) / std::min(x, y);
    };
    ContentRig f;
    auto& w = f.build();
    MicChainLookAndFeel lf; // the app's: the pixels depend on where it draws the box and the label
    w.setLookAndFeel(&lf);
    auto& box = w.muteToggle;
    for (const auto* palette : { &theme::light(), &theme::dark() })
    {
        lf.applyPalette(*palette);
        w.sendLookAndFeelChange();
        HeaderBar::Model m;
        const auto behindText = [&] // just left of the label, which starts 20 px in
        {
            return w.createComponentSnapshot(w.getLocalBounds(), true, 1.f).getPixelAt(box.getX() + 19, box.getBounds().getCentreY());
        };
        const auto near = [](juce::Colour c, juce::uint32 argb) // the snapshot's colour conversion is not exact
        {
            const juce::Colour e(argb);
            return std::abs(c.getRed() - e.getRed()) <= 2 && std::abs(c.getGreen() - e.getGreen()) <= 2 && std::abs(c.getBlue() - e.getBlue()) <= 2;
        };
        for (const bool muted : { true, false })
        {
            m.muted = muted;
            w.setModel(m);
            const auto text = box.findColour(juce::ToggleButton::textColourId);
            CAPTURE(muted, palette == &theme::dark());
            CHECK(near(behindText(), palette->surface));
            CHECK(text == juce::Colour(palette->ink)); // like every other checkbox
            CHECK(contrast(text, juce::Colour(palette->surface)) >= 4.5f);
        }
    }
    lf.applyPalette(theme::light());
    w.setLookAndFeel(nullptr);
}

TEST_CASE("Content: a model refresh repaints for mute only when it changes, and only there (#20)", "[ui][window]")
{
    struct Dirty : juce::CachedComponentImage // records what is asked to be repainted
    {
        explicit Dirty(std::vector<juce::Rectangle<int>>& a) : areas(a) {}
        void paint(juce::Graphics&) override {}
        bool invalidateAll() override { areas.push_back({ 0, 0, 10000, 10000 }); return true; }
        bool invalidate(const juce::Rectangle<int>& r) override { areas.push_back(r); return true; }
        void releaseResources() override {}
        std::vector<juce::Rectangle<int>>& areas;
    };
    ContentRig f;
    auto& w = f.build();
    std::vector<juce::Rectangle<int>> areas;
    w.setCachedComponentImage(new Dirty(areas));
    HeaderBar::Model m;
    for (const bool muted : { true, false })
    {
        m.muted = muted;
        areas.clear();
        w.setModel(m);
        CHECK(std::any_of(areas.begin(), areas.end(), [&](auto r) { return r.intersects(w.muteToggle.getBounds()); }));
        CHECK(std::none_of(areas.begin(), areas.end(), [&](auto r) { return r.contains(w.getLocalBounds()); }));
        areas.clear();
        w.setModel(m); // the next refresh, 4 a second
        CHECK(std::none_of(areas.begin(), areas.end(), [&](auto r) { return r.intersects(w.muteToggle.getBounds()); }));
    }
    w.setCachedComponentImage(nullptr);
}

TEST_CASE("MainWindow: opens at 826x720, min 826x560", "[ui][window]")
{
    ContentRig f;
    MainWindow win(f.c, f.r, f.store, f.known, f.scanner, f.dir.getChildFile("plugins.xml"), false);
    CHECK_FALSE(win.isVisible());
    CHECK(win.getContentComponent()->getWidth() == 826);
    CHECK(win.getContentComponent()->getHeight() == 720);
    REQUIRE(win.getConstrainer() != nullptr);
    CHECK(win.getConstrainer()->getMinimumWidth() == 826);
    CHECK(win.getConstrainer()->getMinimumHeight() == 560);
}

TEST_CASE("Content: has a tooltip window, non-opaque so its rounded corners stay clear", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    CHECK_FALSE(w.tooltips.isOpaque());
}

TEST_CASE("Content: version label bottom-right on every screen, click-through, follows resizes", "[ui][window]")
{
    CHECK(appVersionLabel() == "v" + juce::String(JUCE_APPLICATION_VERSION_STRING));
    ContentRig f;
    f.c.insert(0, "compressor");
    auto& w = f.build();
    auto& v = w.version;
    CHECK(v.text == appVersionLabel());
    CHECK(v.getParentComponent() == &w);
    CHECK(w.getIndexOfChildComponent(&v) == w.getNumChildComponents() - 1); // on top of the body screens
    bool self = true, kids = true;
    v.getInterceptsMouseClicks(self, kids);
    CHECK_FALSE(self);
    CHECK_FALSE(kids);
    CHECK(v.getRight() == 826 - 12);
    CHECK(v.getY() == 696);
    CHECK(v.getHeight() == 15);
    CHECK(v.getY() == w.canvas.latencyView.getY()); // same line as the sidebar footer
    for (auto id : { NodeCanvas::sourceEntryId, f.c.entryId(0), NodeCanvas::sinkEntryId, NodeCanvas::addChainEntryId })
    {
        w.select(id);
        CHECK(v.isVisible());
        CHECK(w.getComponentAt(v.getBounds().getCentre()) != &v); // clicks reach what is under it
    }
    w.setSize(1000, 800);
    CHECK(v.getRight() == 1000 - 12);
    CHECK(v.getBottom() == 800 - 24 + 15);
}

TEST_CASE("Content: scrolled body content and scrollbars end above the version label", "[ui][window]")
{
    ContentRig f;
    for (int i = 0; i < 30; ++i) f.addPlugin("Plugin " + juce::String(i), "Apple"); // a long Add Chain list
    const auto eq = f.c.insert(0, "eq");
    auto& w = f.build();
    auto& v = w.version;
    // every visible leaf component, clipped by its ancestors, in Content coordinates
    std::function<void(juce::Component&, juce::Rectangle<int>, std::vector<std::pair<juce::Component*, juce::Rectangle<int>>>&)> leaves;
    leaves = [&](juce::Component& c, juce::Rectangle<int> clip, auto& out)
    {
        const auto r = w.getLocalArea(&c, c.getLocalBounds()).getIntersection(clip);
        if (&c == &v || !c.isVisible() || r.isEmpty()) return;
        if (c.getNumChildComponents() == 0) out.push_back({ &c, r });
        for (auto* k : c.getChildren()) leaves(*k, r, out);
    };
    for (int h : { 720, 560 })
    {
        w.setSize(826, h);
        for (auto id : { eq, NodeCanvas::addChainEntryId, NodeCanvas::sinkEntryId })
        {
            w.select(id);
            if (id == NodeCanvas::addChainEntryId && !w.addPanel.isExpanded("Apple")) w.addPanel.groupButton("Apple")->onClick();
            int viewports = 0;
            for (auto* screen : { (juce::Component*) &w.inspector, (juce::Component*) &w.addPanel })
            {
                if (!screen->isVisible()) continue;
                CHECK(screen->getBottom() <= v.getY() - 4);
                for (auto* k : screen->getChildren())
                    if (auto* vp = dynamic_cast<juce::Viewport*>(k); vp != nullptr && vp->isVisible())
                    {
                        ++viewports;
                        vp->setViewPosition(0, 100000); // scrolled to the bottom
                        CHECK(w.getLocalArea(vp, vp->getLocalBounds()).getBottom() <= v.getY() - 4);
                        if (id != NodeCanvas::sinkEntryId) CHECK(vp->getVerticalScrollBar().isVisible()); // really overflows
                    }
            }
            if (id != NodeCanvas::sinkEntryId) CHECK(viewports > 0);
            std::vector<std::pair<juce::Component*, juce::Rectangle<int>>> found;
            leaves(w, w.getLocalBounds(), found);
            CHECK(found.size() > 5);
            for (auto& [c, r] : found)
            {
                INFO(h << " " << c->getName() << " " << typeid(*c).name() << " " << r.toString());
                CHECK_FALSE(r.intersects(v.getBounds()));
            }
        }
    }
}

TEST_CASE("Content: the version label keeps the version and adds a clickable update link", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    auto& v = w.version;
    const auto plain = v.getWidth();
    int clicks = 0;
    w.onUpdateClicked = [&] { ++clicks; };
    w.setUpdate("Update to v0.2.0", true);
    CHECK(v.text == appVersionLabel() + " update"); // the menus name the new version
    CHECK(v.getWidth() >= juce::GlyphArrangement::getStringWidth(v.font, v.text));
    CHECK(v.getWidth() > plain);
    CHECK(v.getRight() == w.getWidth() - 12);
    CHECK(w.getComponentAt(v.getBounds().getCentre()) == &v);
    v.click();
    CHECK(clicks == 1);
    w.setUpdate("Downloading update... 40%", false);
    CHECK(v.text == appVersionLabel() + " Downloading update... 40%");
    CHECK(w.getComponentAt(v.getBounds().getCentre()) != &v);
    v.click();
    CHECK(clicks == 1);
    w.setUpdate({}, false);
    CHECK(v.text == appVersionLabel());
    CHECK(v.getWidth() == plain);
}

TEST_CASE("Content: with audio stopped, no node dies while the inspector still shows it")
{
    static micchain::Inspector* shown = nullptr;
    static int diedWhileShown = 0;
    struct Probe : micchain::GainNode
    {
        ~Probe() override { if (shown != nullptr && shown->node() == this) ++diedWhileShown; }
    };
    diedWhileShown = 0;
    ContentRig f;
    f.r.registerNode("gain", "Gain", [] { return std::make_unique<Probe>(); });
    f.c.loadDefault();
    auto& w = f.build();
    const auto id = f.c.entryId(0);
    w.select(id);
    REQUIRE(w.inspector.node() == f.c.liveNode(id));
    shown = &w.inspector;
    SECTION("reorder") { f.c.move(id, 1); CHECK(w.inspector.node() == f.c.liveNode(id)); }
    SECTION("remove") { f.c.remove(id); CHECK(w.inspector.node() == nullptr); }
    SECTION("load a chain") { f.c.loadDefault(); CHECK(w.inspector.node() == nullptr); }
    CHECK(diedWhileShown == 0);
    shown = nullptr;
}

TEST_CASE("Content: the save warning is above every screen and goes away", "[ui][window]")
{
    ContentRig f;
    const auto comp = f.c.insert(0, "compressor");
    auto& w = f.build();
    auto& warn = w.saveWarning;
    CHECK_FALSE(warn.isVisible());
    w.select(comp);
    const auto before = w.inspector.getBounds();
    const juce::String text = "Changes are not being saved, because the saved chain could not be read when MicChain started. Check the permissions of "
                              "/Users/firstname.lastname/Library/Application Support/MicChain/current.xml, then quit and reopen MicChain.";
    w.setSaveWarning(text);
    CHECK(warn.getText() == text);
    CHECK(warn.getTooltip() == text);
    for (auto id : { ChainController::invalidId, NodeCanvas::sourceEntryId, comp, NodeCanvas::sinkEntryId, NodeCanvas::addChainEntryId })
    {
        w.select(id);
        CHECK(warn.isVisible());
        CHECK(warn.getX() >= MainWindow::Content::sidebarW);
        CHECK(warn.getRight() <= w.getWidth());
        CHECK(warn.getBottom() <= w.inspector.getY());
        CHECK(warn.getBottom() <= w.addPanel.getY());
        juce::AttributedString a;
        a.append(text, warn.getFont());
        juce::TextLayout layout;
        layout.createLayout(a, (float) warn.getWidth());
        CHECK(layout.getHeight() <= (float) warn.getHeight());
    }
    w.select(comp);
    w.setSaveWarning({});
    CHECK_FALSE(warn.isVisible());
    CHECK(w.inspector.getBounds() == before);
}

TEST_CASE("Content: the save warning is red text on the surface in both themes", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    w.setSaveWarning("Changes are not being saved. Check the free disk space.");
    for (auto* p : { &theme::light(), &theme::dark() })
    {
        theme::setCurrent(*p);
        const auto img = w.createComponentSnapshot(w.saveWarning.getBounds(), false);
        int red = 0;
        for (int y = 0; y < img.getHeight(); ++y)
            for (int x = 0; x < img.getWidth(); ++x)
            {
                const auto c = img.getPixelAt(x, y);
                if (c.getRed() > 200 && c.getGreen() < 80 && c.getBlue() < 80) ++red;
            }
        CHECK(red > 50);
        CHECK(img.getPixelAt(img.getWidth() - 1, img.getHeight() - 1) == juce::Colour(p->surface));
    }
    theme::setCurrent(theme::light());
}

namespace
{
juce::StringArray typesIn(const juce::ValueTree& t)
{
    juce::StringArray ids;
    for (auto node : t.getChildWithName("Chain")) ids.add(node["typeId"].toString());
    return ids;
}
}

TEST_CASE("Content: a preset that cannot be saved is reported once and does not become current", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    juce::StringArray errors;
    w.showError = [&](const juce::String& e) { errors.add(e); };
    REQUIRE(f.store.presetsDir().replaceWithText("not a folder"));
    w.prepareSave()("Voice");
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].contains("\"Voice\""));
    CHECK(errors[0].contains(f.store.presetsDir().getFullPathName()));
    CHECK(w.current.isEmpty());
    REQUIRE(f.store.presetsDir().deleteFile());
    w.prepareSave()("Voice");
    CHECK(errors.size() == 1);
    CHECK(w.current == "Voice");
}

TEST_CASE("Content: loading a preset reports left-out nodes and failures, and nothing else", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    auto file = [&](const juce::String& name) { return f.store.presetsDir().getChildFile(name + ".xml"); };
    f.c.insert(0, "gate");
    f.c.insert(1, "gain");
    w.prepareSave()("Good");
    const auto good = file("Good").loadFileAsString();

    CHECK(w.loadPreset("Good").isEmpty());
    REQUIRE(file("Invalid value").replaceWithText(good.replace("id=\"threshold\" value=\"", "id=\"threshold\" value=\"x")));
    REQUIRE(file("Invalid value").loadFileAsString() != good);
    CHECK(w.loadPreset("Invalid value").isEmpty()); // harmless correction

    REQUIRE(file("Newer").replaceWithText(good.replace("typeId=\"gain\"", "typeId=\"future\"")));
    const auto newer = file("Newer").loadFileAsString();
    const auto partial = w.loadPreset("Newer");
    CHECK(partial.contains("\"Newer\""));
    CHECK(partial.contains("\"future\""));
    CHECK_FALSE(partial.contains("now empty"));
    CHECK(f.c.size() == 1);
    CHECK(w.current == "Newer");
    CHECK(file("Newer").loadFileAsString() == newer);

    REQUIRE(file("Damaged").replaceWithText("<MicChain version=\"1\"><Chain> x"));
    for (auto* name : { "Damaged", "Deleted" })
    {
        const auto failed = w.loadPreset(name);
        CHECK(failed.contains(juce::String(name).quoted()));
        CHECK(failed.contains(f.store.presetsDir().getFullPathName()));
        CHECK(f.c.size() == 1);
        CHECK(w.current == "Newer");
    }

    REQUIRE(file("All unknown").replaceWithText(newer.replace("typeId=\"gate\"", "typeId=\"future\"")));
    CHECK(w.loadPreset("All unknown").contains("now empty"));
}

// The status item menu can load another preset while the "Delete preset?" question is open.
TEST_CASE("Content: Delete current deletes the preset the question names", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    juce::String question;
    std::function<void()> yes;
    w.confirm = [&](const juce::String& text, std::function<void()> y) { question = text; yes = std::move(y); };
    w.prepareSave()("One");
    w.prepareSave()("Two");
    w.deleteCurrent();
    CHECK(question.contains("\"Two\""));
    w.loadPreset("One");
    yes();
    CHECK(f.store.presetNames() == juce::StringArray { "One" });
    CHECK(w.current == "One");
    w.deleteCurrent();
    yes();
    CHECK(f.store.presetNames().isEmpty());
    CHECK(w.current.isEmpty());
}

// The status item menu can load another preset while the "Save as" dialog or the overwrite question is open.
TEST_CASE("Content: Save as saves the chain it was opened for", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    std::function<void()> yes;
    w.confirm = [&](const juce::String&, std::function<void()> y) { yes = std::move(y); };
    auto types = [&](const juce::String& preset) { return typesIn(f.store.loadPreset(preset)); };
    f.c.insert(0, "gate");
    w.prepareSave()("Other");
    f.c.insert(1, "gain");
    const juce::StringArray opened { "gate", "gain" };

    const auto save = w.prepareSave();
    SECTION("a preset is loaded")
    {
        w.loadPreset("Other");
        save("Mine");
        CHECK(types("Mine") == opened);
        CHECK(w.current == "Other"); // the chain in the window
        CHECK(f.c.size() == 1);
    }
    SECTION("a preset is loaded during the overwrite question")
    {
        save("Other");
        REQUIRE(yes);
        w.loadPreset("Other");
        yes();
        CHECK(types("Other") == opened);
    }
    SECTION("the chain is edited")
    {
        f.c.insert(2, "eq");
        save("Mine");
        CHECK(types("Mine") == opened);
        CHECK(w.current == "Mine");
    }
    SECTION("a preset with unknown nodes is loaded")
    {
        REQUIRE(f.store.presetsDir().getChildFile("Newer.xml").replaceWithText(
            f.store.presetsDir().getChildFile("Other.xml").loadFileAsString().replace("typeId=\"gate\"", "typeId=\"future\"")));
        CHECK(w.loadPreset("Newer").isNotEmpty());
        save("Mine");
        CHECK(types("Mine") == opened);
        CHECK(w.current == "Newer");
    }
    SECTION("a preset that cannot be opened changes nothing")
    {
        w.loadPreset("Missing");
        save("Mine");
        CHECK(w.current == "Mine");
    }
}

// Autosave reads the chain while the dialog is open, so what "Save as" holds must not share trees with the nodes.
TEST_CASE("Content: Save as keeps the state of a missing plugin across an autosave", "[ui][window]")
{
    ContentRig f;
    f.r.registerNode("missing", "Missing", [] { return std::make_unique<PlaceholderNode>("missing"); });
    juce::ValueTree state("Plugin");
    state.setProperty("description", "<PLUGIN/>", nullptr);
    state.setProperty("state", "3.kept", nullptr);
    f.c.loadEntries({ { "missing", false, state } });
    auto& w = f.build();
    AutoSaver autosave(f.c, f.store);
    std::function<void()> yes;
    w.confirm = [&](const juce::String&, std::function<void()> y) { yes = std::move(y); };
    auto saved = [&](const juce::ValueTree& t) { return t.getChildWithName("Chain").getChild(0).getChild(0).isEquivalentTo(state); };

    SECTION("during the dialog")
    {
        const auto save = w.prepareSave();
        autosave.tick(0);
        save("Mine");
        CHECK(saved(f.store.loadPreset("Mine")));
    }
    SECTION("during the overwrite question")
    {
        w.prepareSave()("Mine");
        w.prepareSave()("Mine");
        REQUIRE(yes);
        autosave.tick(0);
        yes();
        CHECK(saved(f.store.loadPreset("Mine")));
    }
    SECTION("two trees held at once")
    {
        const auto first = toValueTree(f.c);
        const auto second = toValueTree(f.c);
        CHECK(saved(first));
        CHECK(saved(second));
    }
}

namespace
{
// Some plugins run a message loop while their state is read, so the status item menu can act there.
struct PumpingPlugin : Fake
{
    std::function<void()>& onRead;
    explicit PumpingPlugin(std::function<void()>& f) : onRead(f) {}
    void getStateInformation(juce::MemoryBlock&) override { if (auto read = std::exchange(onRead, nullptr)) read(); }
};
}

TEST_CASE("Content: Save as notices a preset loaded while a plugin state is read", "[ui][window]")
{
    ContentRig f;
    std::function<void()> onRead;
    f.r.registerNode("pumping", "Pumping", [&] { return std::make_unique<PluginNode>(std::make_unique<PumpingPlugin>(onRead), desc("Pumping", "Test")); });
    auto& w = f.build();
    f.c.insert(0, "gate");
    w.prepareSave()("Other");
    f.c.insert(0, "pumping"); // first: the preset loads before the rest of the chain is read
    onRead = [&] { w.loadPreset("Other"); f.rig.e.collectGarbage(); };
    w.prepareSave()("Mine");
    CHECK(w.current == "Other");
    CHECK(typesIn(f.store.loadPreset("Mine")) == juce::StringArray { "pumping", "gate" });
}

// Which names are the same preset depends on the volume: "Other" and "other" are one file on a normal Mac volume, two on Linux.
TEST_CASE("Content: Save as asks before it replaces a preset, and the saved preset is ticked", "[ui][window]")
{
    const auto [first, typed] = GENERATE(table<const char*, const char*>({
        { "Other", "Other" },
        { "Other", "other" },
        { "\xc3\x89t\xc3\xa9", "\xc3\xa9t\xc3\xa9" },   // capital and small e with an accent
        { "Caf\xc3\xa9", "Cafe\xcc\x81" },               // one accented character, or a letter and an accent
        { "Other", "New" } }));
    ContentRig f;
    auto& w = f.build();
    juce::StringArray questions;
    w.confirm = [&](const juce::String& q, std::function<void()> yes) { questions.add(q); yes(); };
    const auto one = juce::String::fromUTF8(first), two = juce::String::fromUTF8(typed);
    CAPTURE(one, two);
    w.prepareSave()(one);
    CHECK(questions.isEmpty());
    CHECK(f.store.presetNames().contains(w.current));
    const auto listed = w.current;
    const bool sameFile = f.store.loadPreset(two).isValid();
    f.c.insert(0, "gate");
    w.prepareSave()(two);
    CHECK(questions == (sameFile ? juce::StringArray { "Overwrite preset \"" + listed + "\"?" } : juce::StringArray {}));
    CHECK(f.store.presetNames().size() == (sameFile ? 1 : 2));
    CHECK(f.store.presetNames().contains(w.current)); // the menus tick the exact name
    CHECK(typesIn(f.store.loadPreset(w.current)) == juce::StringArray { "gate" });
}

namespace
{
juce::MouseEvent mouse(juce::Component& c, juce::Point<float> pos, juce::Point<float> down)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(), pos, juce::ModifierKeys::leftButtonModifier, 0.f, 0.f, 0.f, 0.f, 0.f,
             &c, &c, now, down, now, 1, pos != down };
}
struct ButtonDown // what the window's peer sets while a mouse button is held anywhere in it
{
    ButtonDown() { juce::ModifierKeys::currentModifiers = juce::ModifierKeys::leftButtonModifier; }
    ~ButtonDown() { juce::ModifierKeys::currentModifiers = {}; }
};
}

TEST_CASE("Content: the save warning never moves a control under a held mouse button", "[ui][window]")
{
    const bool appearing = GENERATE(true, false);
    CAPTURE(appearing);
    ContentRig f;
    const auto eq = f.c.insert(0, "eq");
    auto& w = f.build();
    const juce::String text = "Changes are not being saved.";
    const auto before = appearing ? juce::String() : text, after = appearing ? text : juce::String();
    w.setSaveWarning(before);
    w.select(eq);
    auto* ed = w.inspector.eqEditor();
    REQUIRE(ed != nullptr);
    const auto pos = ed->handlePosition(3);
    auto* gain = f.c.liveNode(eq)->apvts.getRawParameterValue("b4_gain");
    const float held = gain->load();
    const auto screenPos = w.getLocalPoint(ed, pos);
    const auto bounds = w.inspector.getBounds();
    auto& tile = *w.canvas.tileForEntry(eq);
    const auto tileBounds = tile.getBounds();
    {
        ButtonDown down;
        ed->mouseDown(mouse(*ed, pos, pos));
        w.setSaveWarning(after);
        ed->mouseDrag(mouse(*ed, ed->getLocalPoint(&w, screenPos), pos)); // the mouse has not moved
        ed->mouseUp(mouse(*ed, pos, pos));
        CHECK(gain->load() == Catch::Approx(held).margin(0.05));
        CHECK(w.inspector.getBounds() == bounds); // so no slider moves either
        CHECK(tile.getBounds() == tileBounds);    // nor a tile being dragged
        CHECK(w.saveWarning.getText() == before);
    }
    w.setSaveWarning(after); // the next poll
    CHECK(w.saveWarning.isVisible() == appearing);
    CHECK((w.inspector.getBounds() != bounds));
    CHECK(tile.getBounds() == tileBounds); // the sidebar never moves
}

TEST_CASE("Content: the save warning says what to do before a long path cuts it off", "[ui][window]")
{
    ContentRig f;
    auto& w = f.build();
    w.setSize(826, 560);
    juce::File dir = f.dir;
    for (int i = 0; i < 4; ++i) dir = dir.getChildFile("a-very-long-folder-name-" + juce::String::repeatedString("x", 60));
    PresetStore store(dir);
    REQUIRE(store.saveCurrent(juce::ValueTree("MicChain")));
    REQUIRE(::chmod(store.currentFile().getFullPathName().toRawUTF8(), 0000) == 0);
    store.loadCurrent();
    ::chmod(store.currentFile().getFullPathName().toRawUTF8(), 0600);
    const auto unread = AutoSaver(f.c, store).problem();
    REQUIRE(f.dir.getChildFile("file").replaceWithText("not a folder"));
    PresetStore broken(f.dir.getChildFile("file").getChildFile(juce::String::repeatedString("y", 200)));
    AutoSaver as(f.c, broken);
    f.c.insert(0, "gain");
    as.flush();
    const auto unwritable = as.problem();

    CHECK(unwritable.contains("not locked"));
    for (auto& text : { unread, unwritable })
    {
        w.setSaveWarning(text);
        const auto instruction = text.upToFirstOccurrenceOf("/", false, false); // everything before the path
        CHECK(instruction.contains(text == unread ? "reopen MicChain" : "disk space"));
        juce::AttributedString a;
        a.append(instruction, w.saveWarning.getFont());
        juce::TextLayout layout;
        layout.createLayout(a, (float) w.saveWarning.getWidth());
        CHECK(layout.getHeight() <= (float) w.saveWarning.getHeight() - w.saveWarning.getFont().getHeight()); // room for the path to start
    }
}

TEST_CASE("Content: a plugin list that cannot be saved is reported once, and the scan result says so", "[ui][window]")
{
    ContentRig f;
    f.scanner.setCandidateProvider([] { return std::vector<ScanCandidate> {}; });
    f.scanner.setRunner([](const juce::String&, const juce::String&) { return ScanResult {}; });
    auto& w = f.build();
    juce::StringArray errors;
    w.showError = [&](const juce::String& e) { errors.add(e); };
    REQUIRE(f.dir.getChildFile("plugins.xml.tmp/x").create().wasOk()); // blocks the save
    w.addPanel.onScan();
    const auto end = juce::Time::getMillisecondCounter() + 5000;
    while (errors.isEmpty() && juce::Time::getMillisecondCounter() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    REQUIRE(errors.size() == 1);
    CHECK(errors[0].contains(f.dir.getFullPathName()));
    CHECK(w.addPanel.scanResult().getText() == "Found 0 plugins, 0 failed. The list could not be saved.");
}

TEST_CASE("Content: an alert does not block the code that shows it", "[ui][window]")
{
    struct NoWindow : juce::LookAndFeel_V4 // JUCE asks it for the alert's window; without one nothing opens on the screen
    {
        juce::AlertWindow* createAlertWindow(const juce::String& title, const juce::String& message, const juce::String& button,
                                             const juce::String&, const juce::String&, juce::MessageBoxIconType icon, int buttons,
                                             juce::Component*) override
        {
            shown.add(message);
            CHECK(title == "MicChain");
            CHECK(button == "OK");
            CHECK(buttons == 1);
            CHECK(icon == juce::MessageBoxIconType::WarningIcon);
            return nullptr;
        }
        juce::StringArray shown;
    } lnf;
    ContentRig f;
    auto& w = f.build();
    juce::LookAndFeel::setDefaultLookAndFeel(&lnf);
    const juce::ScopeGuard restore { [] { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } };
    w.showError("one");
    w.showError("two");
    CHECK(lnf.shown.isEmpty()); // a blocking alert is created inside the call
    const auto end = juce::Time::getMillisecondCounter() + 5000; // work left by earlier tests can come first
    while (lnf.shown.size() < 2 && juce::Time::getMillisecondCounter() < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    CHECK(lnf.shown == juce::StringArray { "one", "two" });
}

// ---- import and export of presets (#99) ----------------------------------------------------------------------------------------

namespace
{
// Stands in for the text dialog, the file dialogs and the messages: no window opens.
struct Dialogs
{
    juce::String title, message, initial;
    std::function<void(const juce::String&)> answer;
    juce::StringArray errors, questions;
    std::function<void()> yes;
    juce::String suggested;
    std::function<void(juce::File)> choose;
    bool saving = false;
    explicit Dialogs(MainWindow::Content& w)
    {
        w.askText = [this](const juce::String& t, const juce::String& m, const juce::String& i, const juce::String&,
                           std::function<void(const juce::String&)> a) { title = t; message = m; initial = i; answer = std::move(a); };
        w.showError = [this](const juce::String& e) { errors.add(e); };
        w.confirm = [this](const juce::String& q, std::function<void()> y) { questions.add(q); yes = std::move(y); };
        w.chooseFile = [this](bool save, const juce::String& name, std::function<void(juce::File)> c)
        {
            saving = save; suggested = name; choose = std::move(c);
        };
    }
};
// A preset file in the rig's folder.
juce::File presetFile(ContentRig& f, const juce::String& name, const juce::ValueTree& root)
{
    const auto file = f.dir.getChildFile("import.json");
    REQUIRE(file.replaceWithText(presetToJson(name, root)));
    return file;
}
juce::ValueTree chainOf(const juce::String& typeId)
{
    juce::ValueTree root("MicChain"), chain("Chain"), node("Node");
    root.setProperty("version", "1", nullptr);
    node.setProperty("typeId", typeId, nullptr);
    chain.addChild(node, -1, nullptr);
    root.addChild(chain, -1, nullptr);
    return root;
}
}

TEST_CASE("Content: the Presets menu has import and export", "[ui][window][preset]")
{
    ContentRig f;
    auto& w = f.build();
    auto menu = w.presetsMenu({ "One" });
    juce::StringArray items;
    for (juce::PopupMenu::MenuItemIterator i(menu); i.next();)
        if (!i.getItem().isSeparator)
        {
            items.add(i.getItem().text);
            CHECK((i.getItem().isEnabled || i.getItem().text == "Delete current"));
        }
    CHECK(items == juce::StringArray { "One", "Save as...", "Delete current", "Import from file...", "Import from link...", "Export..." });

    // and each of the new items does what it says
    Dialogs ui(w);
    int id = 0;
    auto pick = [&](const char* text)
    {
        for (juce::PopupMenu::MenuItemIterator i(menu); i.next();)
            if (i.getItem().text == text) id = i.getItem().itemID;
        w.menuChosen(id, { "One" });
    };
    pick("Import from file...");
    REQUIRE(ui.choose);
    CHECK_FALSE(ui.saving);
    pick("Import from link...");
    CHECK(ui.message.contains("https://"));
    ui.choose = nullptr;
    pick("Export...");
    REQUIRE(ui.choose);
    CHECK(ui.saving);
    CHECK(ui.suggested == "Preset.json"); // no preset selected
}

TEST_CASE("Content: importing saves the preset and leaves the chain alone", "[ui][window][preset]")
{
    ContentRig f;
    const auto d = desc("Echo", "Maker");
    int made = 0;
    f.known.addType(d);
    f.r.registerNode(typeOf(d), "Echo", [&] { ++made; return std::make_unique<PluginNode>(std::make_unique<Fake>("Echo"), d); });
    f.c.insert(0, "gate");
    auto& w = f.build();
    Dialogs ui(w);
    w.prepareSave()("Mine");
    const auto id = f.c.entryId(0);
    auto other = chainOf(typeOf(d));
    juce::ValueTree plugin("Plugin");
    plugin.setProperty("description", d.createXml()->toString(), nullptr);
    plugin.setProperty("state", "", nullptr);
    other.getChild(0).getChild(0).addChild(plugin, -1, nullptr);

    w.importFile();
    REQUIRE(ui.choose);
    ui.choose(presetFile(f, "Theirs", other));
    REQUIRE(ui.answer);
    CHECK(ui.title == "Save preset");
    CHECK(ui.initial == "Theirs");
    CHECK(ui.message.contains("\"Echo\""));
    CHECK_FALSE(ui.message.contains("Not installed"));
    ui.answer(ui.initial);

    CHECK(ui.errors.isEmpty());
    CHECK(f.store.presetNames() == juce::StringArray { "Mine", "Theirs" });
    CHECK(typesIn(f.store.loadPreset("Theirs")) == juce::StringArray { typeOf(d) });
    CHECK(made == 0);
    CHECK(w.current == "Mine");
    CHECK(f.c.size() == 1);
    CHECK(f.c.entryId(0) == id);
}

TEST_CASE("Content: an import asks before it replaces a preset, and the current preset stays", "[ui][window][preset]")
{
    ContentRig f;
    f.c.insert(0, "gate");
    auto& w = f.build();
    Dialogs ui(w);
    w.prepareSave()("Mine");
    const auto file = presetFile(f, "Theirs", chainOf("gain"));
    w.importFile();
    ui.choose(file);
    ui.answer("mine"); // the same file on a normal Mac volume, another one on a case-sensitive volume
    const bool sameFile = !ui.questions.isEmpty();
    if (sameFile)
    {
        CHECK(typesIn(f.store.loadPreset("Mine")) == juce::StringArray { "gate" }); // not before the answer
        ui.yes();
    }
    CHECK(typesIn(f.store.loadPreset("mine")) == juce::StringArray { "gain" });
    CHECK(f.store.presetNames().contains(w.current)); // still ticked in the menus
    CHECK(w.current.equalsIgnoreCase("Mine"));
    CHECK(f.c.size() == 1);
    CHECK(f.c.typeId(0) == "gate");
}

TEST_CASE("Content: a refused import is reported once and saves nothing", "[ui][window][preset]")
{
    ContentRig f;
    auto& w = f.build();
    Dialogs ui(w);
    const auto file = f.dir.getChildFile("import.json");
    REQUIRE(file.replaceWithText("<html></html>"));
    for (auto& chosen : { file, f.dir.getChildFile("not there.json") })
    {
        ui.errors.clear();
        w.importFile();
        ui.choose(chosen);
        CHECK(ui.errors.size() == 1);
        CHECK(ui.errors[0].startsWith("Could not import the preset."));
    }
    w.importFile();
    ui.choose(juce::File()); // Cancel
    CHECK(ui.errors.size() == 1);
    CHECK_FALSE(ui.answer);
    CHECK_FALSE(f.store.presetsDir().exists());
}

TEST_CASE("Content: an illegal name is refused and Cancel saves nothing", "[ui][window][preset]")
{
    ContentRig f;
    auto& w = f.build();
    Dialogs ui(w);
    w.importFile();
    ui.choose(presetFile(f, "Theirs", chainOf("gate")));
    REQUIRE(ui.answer); // Cancel: never called
    CHECK_FALSE(f.store.presetsDir().exists());

    // "~..." is a path outside every folder to juce::File::getChildFile()
    for (auto* name : { "../../out", "..", ".hidden", "", "   ", "~", "~root", "~/x", "  ~x" })
    {
        ui.errors.clear();
        w.importFile();
        ui.choose(presetFile(f, name, chainOf("gate")));
        ui.answer(ui.initial);
        REQUIRE(ui.errors.size() == 1);
        CHECK(ui.errors[0].startsWith("Illegal preset name"));
        CHECK_FALSE(f.store.presetsDir().exists());
    }
    // other names end up as one file in the presets folder
    for (auto* name : { "a/../../b", "C:\\x", "con", "current", "x\ny", "CON.xml" })
    {
        ui.errors.clear();
        w.importFile();
        ui.choose(presetFile(f, name, chainOf("gate")));
        ui.answer(ui.initial);
        CHECK(ui.errors.isEmpty());
    }
    CHECK(f.store.presetsDir().findChildFiles(juce::File::findFiles, true).size() == 6);
    CHECK(f.store.presetsDir().getNumberOfChildFiles(juce::File::findDirectories) == 0);
    CHECK_FALSE(f.dir.getChildFile("current.xml").exists());
    CHECK_FALSE(f.dir.getChildFile("b.xml").exists());
}

TEST_CASE("Content: the import dialog has the name from the file and names used and missing plugins", "[ui][window][preset]")
{
    ContentRig f;
    const auto here = desc("Here", "Maker"), gone = desc(juce::String::repeatedString("g", 500), "Maker");
    f.known.addType(here);
    auto root = chainOf(typeOf(here));
    root.getChild(0).addChild(chainOf(typeOf(gone)).getChild(0).getChild(0).createCopy(), -1, nullptr);
    int i = 0;
    for (auto& d : { here, gone })
    {
        juce::ValueTree plugin("Plugin");
        plugin.setProperty("description", d.createXml()->toString(), nullptr);
        plugin.setProperty("state", "", nullptr);
        root.getChild(0).getChild(i++).addChild(plugin, -1, nullptr);
    }
    auto& w = f.build();
    Dialogs ui(w);
    w.importFile();
    ui.choose(presetFile(f, juce::String::repeatedString("n", 10000), root));
    REQUIRE(ui.answer);
    CHECK(ui.initial == juce::String::repeatedString("n", 200));
    const auto missing = ui.message.fromFirstOccurrenceOf("Not installed", false, false);
    CHECK(missing.contains("\"ggg"));
    CHECK_FALSE(missing.contains("\"Here\""));
    CHECK(ui.message.contains("\"Here\""));
    CHECK(ui.message.length() < 500);
    ui.answer("Short");
    CHECK(typesIn(f.store.loadPreset("Short")) == juce::StringArray { typeOf(here), typeOf(gone) });

    w.importFile();
    ui.choose(presetFile(f, "Plain", chainOf("gate")));
    CHECK(ui.message.contains("no plugins"));
}

TEST_CASE("Content: the menu shows a link that is loading and cancels it", "[ui][window][preset]")
{
    ContentRig f;
    auto& w = f.build();
    Dialogs ui(w);
    std::function<void(ImportedPreset)> arrive;
    w.loadLink = [&](const juce::String&, std::function<void(ImportedPreset)> done) { arrive = std::move(done); };
    auto items = [&]
    {
        juce::StringArray texts;
        auto menu = w.presetsMenu({});
        for (juce::PopupMenu::MenuItemIterator i(menu); i.next();) texts.add(i.getItem().text);
        return texts;
    };
    auto pick = [&](const char* text)
    {
        auto menu = w.presetsMenu({});
        int id = 0;
        for (juce::PopupMenu::MenuItemIterator i(menu); i.next();)
            if (i.getItem().text == text) id = i.getItem().itemID;
        REQUIRE(id != 0);
        w.menuChosen(id, {});
    };
    pick("Import from link...");
    ui.answer("https://example.com/a.json");
    CHECK(items().contains("Cancel loading the link"));
    CHECK_FALSE(items().contains("Import from link..."));
    SECTION("cancelled")
    {
        ui.answer = nullptr;
        pick("Cancel loading the link");
        CHECK(items().contains("Import from link..."));
        CHECK_FALSE(ui.answer); // cancelling asks nothing
        const auto late = arrive;
        pick("Import from link...");
        ui.answer("https://example.com/b.json");
        ui.title = {};
        late({ "Late", {}, chainOf("gate") });
        CHECK(ui.title.isEmpty());
        CHECK(ui.errors.isEmpty());
        CHECK(items().contains("Cancel loading the link")); // the second one is still loading
    }
    SECTION("arrived")
    {
        arrive({ {}, "No.", {} });
        CHECK(items().contains("Import from link..."));
        CHECK(ui.errors.size() == 1);
    }
}

// The real loader, against a server on this computer that never finishes the TLS handshake.
TEST_CASE("Content: cancelling a link closes its connection", "[ui][window][preset]")
{
    ContentRig f;
    auto& w = f.build();
    Dialogs ui(w);
    juce::StreamingSocket listener;
    REQUIRE(listener.createListener(0, "127.0.0.1"));
    w.importLink();
    ui.answer("https://127.0.0.1:" + juce::String(listener.getBoundPort()) + "/a.json");
    REQUIRE(listener.waitUntilReady(true, 10000) == 1);
    const std::unique_ptr<juce::StreamingSocket> server(listener.waitForNextConnection());
    REQUIRE(server != nullptr);
    w.cancelLink();
    char buffer[4096];
    bool closed = false;
    const auto end = juce::Time::getMillisecondCounter() + 10000;
    while (!closed && juce::Time::getMillisecondCounter() < end)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        if (server->waitUntilReady(true, 10) == 1) closed = server->read(buffer, sizeof(buffer), false) <= 0;
    }
    CHECK(closed);
    CHECK(ui.errors.isEmpty());
}

TEST_CASE("Content: plugin names in other scripts are readable in the import dialog, hidden characters are not", "[ui][window][preset]")
{
    ContentRig f;
    const auto name = juce::String::fromUTF8("\xe6\x97\xa5\xe6\x9c\xac \xd7\x90 \xc3\xa9 \xf0\x9f\x91\xa8\xe2\x80\x8d\xf0\x9f\x91\xa9");
    auto d = desc(name + juce::String::fromUTF8("\xe2\x80\xae\xe2\x80\x8b\n") + "x", "Maker");
    auto root = chainOf(typeOf(d));
    juce::ValueTree plugin("Plugin");
    plugin.setProperty("description", d.createXml()->toString(), nullptr);
    plugin.setProperty("state", "", nullptr);
    root.getChild(0).getChild(0).addChild(plugin, -1, nullptr);
    auto& w = f.build();
    Dialogs ui(w);
    w.importFile();
    ui.choose(presetFile(f, "Theirs", root));
    CHECK(ui.message.contains("\"" + name + " x\""));
    for (auto c : { 0x202e, 0x200b }) CHECK_FALSE(ui.message.containsChar((juce::juce_wchar) c));
    // ids in the message for an unknown node stay as before
    CHECK(shownList({ name }) == "\"?? ? ? ???\"");
}

TEST_CASE("Content: the text field of a dialog has a title for VoiceOver", "[ui][window][preset]")
{
    // made, never shown
    auto save = MainWindow::Content::makeTextDialog("Save preset", "This preset uses no plugins.\n\nPreset name:", "Voice", "Save");
    CHECK(save->getTextEditor("text")->getTitle() == "Preset name");
    CHECK(save->getTextEditor("text")->getText() == "Voice");
    CHECK_FALSE(save->isVisible());
    auto link = MainWindow::Content::makeTextDialog("Import preset", "Direct link to a preset file (https://):", {}, "Load");
    CHECK(link->getTextEditor("text")->getTitle() == "Direct link to a preset file (https://)");
}

TEST_CASE("Content: export writes a file that can be imported", "[ui][window][preset]")
{
    ContentRig f;
    f.c.insert(0, "gate");
    f.c.insert(1, "gain");
    auto& w = f.build();
    Dialogs ui(w);
    w.prepareSave()("Voice");
    w.exportPreset();
    REQUIRE(ui.choose);
    CHECK(ui.saving);
    CHECK(ui.suggested == "Voice.json");
    f.c.insert(2, "eq"); // the chain as it was when Export was chosen
    const auto file = f.dir.getChildFile("out.json");
    ui.choose(file);
    CHECK(ui.errors.isEmpty());
    juce::FileInputStream in(file);
    REQUIRE(in.openedOk());
    const auto got = readPreset(in);
    CHECK(got.error == "");
    CHECK(got.name == "Voice");
    CHECK(typesIn(got.tree) == juce::StringArray { "gate", "gain" });
    w.exportPreset();
    ui.choose(juce::File()); // Cancel
    CHECK(ui.errors.isEmpty());
}

TEST_CASE("Content: export to a file whose name starts with a tilde stays in the chosen folder", "[ui][window][preset]")
{
    ContentRig f;
    auto& w = f.build();
    Dialogs ui(w);
    w.exportPreset();
    const auto file = juce::File(f.dir.getFullPathName() + "/~out.json");
    const auto before = juce::File::getCurrentWorkingDirectory();
    const juce::ScopeGuard restore { [&] { before.setAsCurrentWorkingDirectory(); } };
    REQUIRE(juce::File("/").setAsCurrentWorkingDirectory()); // the app's, where nothing can be written
    ui.choose(file);
    CHECK(ui.errors.isEmpty());
    CHECK(file.existsAsFile());
}

// The save dialog asked about this one file, so nothing beside it is touched.
TEST_CASE("Content: export writes into the chosen file and leaves its neighbours and links", "[ui][window][preset]")
{
    ContentRig f;
    f.c.insert(0, "gate");
    auto& w = f.build();
    Dialogs ui(w);
    auto exportTo = [&](const juce::File& file)
    {
        w.exportPreset();
        ui.choose(file);
        CHECK(ui.errors.isEmpty());
    };
    auto imports = [](const juce::File& file)
    {
        juce::FileInputStream in(file);
        return in.openedOk() && readPreset(in).error.isEmpty();
    };
    SECTION("a file beside it with the name .json.tmp")
    {
        const auto beside = f.dir.getChildFile("out.json.tmp");
        REQUIRE(beside.replaceWithText("mine"));
        exportTo(f.dir.getChildFile("out.json"));
        CHECK(beside.loadFileAsString() == "mine");
        CHECK(imports(f.dir.getChildFile("out.json")));
    }
    SECTION("a longer file is replaced")
    {
        const auto file = f.dir.getChildFile("out.json");
        REQUIRE(file.replaceWithText(juce::String::repeatedString("x", 100000)));
        exportTo(file);
        CHECK(imports(file));
    }
    SECTION("a symbolic link")
    {
        const auto target = f.dir.getChildFile("target.json"), link = f.dir.getChildFile("out.json");
        REQUIRE(target.replaceWithText("old"));
        REQUIRE(target.createSymbolicLink(link, false));
        exportTo(link);
        CHECK(link.isSymbolicLink());
        CHECK(imports(target));
    }
    SECTION("a read-only file is left alone")
    {
        const auto file = f.dir.getChildFile("out.json");
        REQUIRE(file.replaceWithText("old"));
        REQUIRE(chmod(file.getFullPathName().toRawUTF8(), 0400) == 0);
        w.exportPreset();
        ui.choose(file);
        REQUIRE(ui.errors.size() == 1);
        CHECK_FALSE(ui.errors[0].contains("incomplete"));
        CHECK(file.loadFileAsString() == "old");
    }
}

TEST_CASE("Content: an export that stops part way says that the file is incomplete", "[ui][window][preset]")
{
    ContentRig f;
    auto& w = f.build();
    Dialogs ui(w);
    const auto file = f.dir.getChildFile("out.json");
    REQUIRE(file.replaceWithText("old"));
    w.exportPreset();
    {
        const FileSizeLimit full(10);
        ui.choose(file);
    }
    REQUIRE(ui.errors.size() == 1);
    CHECK(ui.errors[0].contains("out.json"));
    CHECK(ui.errors[0].contains("incomplete"));
}

TEST_CASE("Content: export says why a chain cannot be exported", "[ui][window][preset]")
{
    ContentRig f;
    const auto d = desc(juce::String::repeatedString("W", 20000), "Maker");
    f.known.addType(d);
    f.r.registerNode(typeOf(d), "Long", [d] { return std::make_unique<PluginNode>(std::make_unique<Fake>("Long"), d); });
    f.c.insert(0, typeOf(d));
    auto& w = f.build();
    Dialogs ui(w);
    w.exportPreset();
    CHECK_FALSE(ui.choose);
    REQUIRE(ui.errors.size() == 1);
    CHECK(ui.errors[0] == "Could not export the preset. It has a name or a value longer than 16 KB.");
}

TEST_CASE("Content: a failed export is reported", "[ui][window][preset]")
{
    ContentRig f;
    auto& w = f.build();
    Dialogs ui(w);
    const auto notAFolder = f.dir.getChildFile("file");
    REQUIRE(notAFolder.replaceWithText("x"));
    w.exportPreset();
    ui.choose(notAFolder.getChildFile("out.json"));
    REQUIRE(ui.errors.size() == 1);
    CHECK(ui.errors[0].contains("out.json"));

    for (int i = 0; i < 101; ++i) f.c.insert(i, "gain"); // nothing is written that could not be imported
    ui.choose = nullptr;
    w.exportPreset();
    CHECK_FALSE(ui.choose);
    REQUIRE(ui.errors.size() == 2);
    CHECK(ui.errors[1].contains("100 nodes"));
}

TEST_CASE("Content: loading a link returns before the answer arrives", "[ui][window][preset]")
{
    ContentRig f;
    auto& w = f.build();
    Dialogs ui(w);
    juce::String asked;
    std::function<void(ImportedPreset)> arrive;
    w.loadLink = [&](const juce::String& link, std::function<void(ImportedPreset)> done) { asked = link; arrive = std::move(done); };
    w.importLink();
    REQUIRE(ui.answer);
    ui.answer("  https://example.com/voice.json \n");
    CHECK(asked == "https://example.com/voice.json");
    REQUIRE(arrive);
    CHECK(ui.title != "Save preset");
    CHECK(ui.errors.isEmpty());
    CHECK_FALSE(f.store.presetsDir().exists());
    SECTION("a preset")
    {
        const auto json = presetToJson("Linked", chainOf("gate"));
        arrive(presetFromJson({ json.toRawUTF8(), json.getNumBytesAsUTF8() }));
        CHECK(ui.title == "Save preset");
        ui.answer(ui.initial);
        CHECK(f.store.presetNames() == juce::StringArray { "Linked" });
        CHECK(w.current.isEmpty());
        CHECK(f.c.size() == 0);
    }
    SECTION("an error")
    {
        arrive({ {}, "The server answered with error 404.", {} });
        CHECK(ui.errors == juce::StringArray { "Could not import the preset. The server answered with error 404." });
        CHECK_FALSE(f.store.presetsDir().exists());
    }
    SECTION("after the window is gone")
    {
        f.content.reset();
        arrive({ {}, "late", {} });
        CHECK(ui.errors.isEmpty());
    }
}

// ---- a preset chosen while the chain is changing (#127) --------------------------------------------------------------------------

namespace
{
// A chain with a plugin that runs code (a message loop, in a real one) at one moment of a chain change.
struct ChangingRig : ContentRig, juce::ChangeListener
{
    std::function<void()> onCreate, onPrepare, onNotify, onDestroy;
    static void once(std::function<void()>& f) { if (auto g = std::exchange(f, nullptr)) g(); }
    struct Slow : Fake
    {
        ChangingRig& rig;
        explicit Slow(ChangingRig& x) : Fake("Slow"), rig(x) {}
        ~Slow() override { once(rig.onDestroy); }
        void prepareToPlay(double, int) override { once(rig.onPrepare); }
    };
    MainWindow::Content& w;
    Dialogs ui { w };
    const juce::StringArray names { "A", "B", "Start" };

    ChangingRig() : w(build())
    {
        r.registerNode("slow", "Slow", [this]
        {
            once(onCreate);
            return std::make_unique<PluginNode>(std::make_unique<Slow>(*this), desc("Slow", "Test"));
        });
        save("A", { "gate" });
        save("B", { "slow", "eq", "gain" });
        save("Start", { "slow", "limiter" });
        choose("Start");
        c.addChangeListener(this);
    }
    ~ChangingRig() override { c.removeChangeListener(this); }
    void changeListenerCallback(juce::ChangeBroadcaster*) override { once(onNotify); }
    void save(const juce::String& name, const std::vector<juce::String>& types)
    {
        std::vector<ChainController::EntrySpec> specs;
        for (auto& t : types) specs.push_back({ t, false, {} });
        c.loadEntries(specs);
        REQUIRE(store.savePreset(name, toValueTree(c)));
    }
    void choose(const juce::String& name) { w.menuChosen(names.indexOf(name) + 1, names); }
    juce::StringArray chain() const { return typesIn(toValueTree(c)); }
};
}

TEST_CASE("Content: a preset chosen while the chain is changing is refused with a message", "[ui][window][preset]")
{
    ChangingRig f;
    auto& w = f.w;
    const auto moment = GENERATE(&ChangingRig::onCreate, &ChangingRig::onPrepare, &ChangingRig::onNotify);
    const juce::String action = GENERATE("load", "add", "remove", "move", "reload");
    CAPTURE(action, moment == &ChangingRig::onCreate, moment == &ChangingRig::onPrepare);
    REQUIRE(f.chain() == juce::StringArray { "slow", "limiter" });

    const int loads = w.loads;
    int chosen = 0;
    f.*moment = [&]
    {
        const auto before = f.chain();
        for (int i = 0; i < 2; ++i) // the second while the first message is still open
        {
            f.choose("A");
            ++chosen;
            CHECK(f.chain() == before);
            CHECK(w.current == "Start");
            CHECK(w.loads == loads);
        }
    };
    juce::StringArray expected { "slow", "limiter" };
    if (action == "load") { f.choose("B"); expected = { "slow", "eq", "gain" }; }
    if (action == "add") { w.appendNode("slow"); expected.add("slow"); }
    if (action == "remove") { CHECK(f.c.remove(f.c.entryId(1))); expected.remove(1); }
    if (action == "move") { CHECK(f.c.move(f.c.entryId(0), 1)); expected.move(0, 1); }
    if (action == "reload") f.c.reload();

    CHECK(chosen == 2);
    const juce::String message = "MicChain is still changing the chain, so the preset \"A\" was not loaded. Try again when the change is done.";
    CHECK(f.ui.errors == juce::StringArray { message, message });
    CHECK(f.chain() == expected);
    CHECK(w.current == (action == "load" ? "B" : "Start"));

    // "Save as..." with the suggested name must not put this chain into the refused preset
    w.saveAs();
    CHECK(f.ui.initial == w.current);
    f.ui.answer(f.ui.initial);
    REQUIRE(f.ui.yes);
    f.ui.yes();
    CHECK(typesIn(f.store.loadPreset(w.current)) == expected);
    CHECK(typesIn(f.store.loadPreset("A")) == juce::StringArray { "gate" });

    f.choose("A"); // the change is done
    CHECK(f.ui.errors.size() == 2);
    CHECK(f.chain() == juce::StringArray { "gate" });
    CHECK(w.current == "A");
}

TEST_CASE("Content: presets load again after a plugin threw during a chain change", "[ui][window][preset]")
{
    ChangingRig f;
    const auto moment = GENERATE(&ChangingRig::onCreate, &ChangingRig::onPrepare, &ChangingRig::onNotify);
    const bool load = GENERATE(true, false);
    f.*moment = [] { throw std::runtime_error("plugin"); };
    if (load) CHECK_THROWS(f.choose("B"));
    else CHECK_THROWS(f.w.appendNode("slow"));
    f.choose("A");
    CHECK(f.ui.errors.isEmpty());
    CHECK(f.chain() == juce::StringArray { "gate" });
    CHECK(f.w.current == "A");
}

TEST_CASE("Content: a preset chosen after an edit inside a chain change is refused too", "[ui][window][preset]")
{
    ChangingRig f;
    f.onNotify = [&] { f.c.insert(0, "gain"); f.choose("A"); };
    f.choose("B");
    CHECK(f.ui.errors.size() == 1);
    CHECK(f.chain() == juce::StringArray { "gain", "slow", "eq", "gain" });
    CHECK(f.w.current == "B");
}

TEST_CASE("Content: a preset chosen while a removed plugin closes", "[ui][window][preset]")
{
    ChangingRig f;
    f.c.remove(f.c.entryId(0)); // the old plugin is kept until the next collection
    f.onDestroy = [&] { f.choose("A"); };

    SECTION("is refused if another preset is being loaded")
    {
        f.choose("B");
        CHECK(f.ui.errors.size() == 1);
        CHECK(f.chain() == juce::StringArray { "slow", "eq", "gain" });
        CHECK(f.w.current == "B");
    }
    SECTION("is the one that Save as suggests and saves")
    {
        f.w.saveAs();
        CHECK(f.ui.errors.isEmpty());
        CHECK(f.w.current == "A");
        CHECK(f.ui.initial == "A");
        f.ui.answer("Copy");
        CHECK(typesIn(f.store.loadPreset("Copy")) == juce::StringArray { "gate" });
    }
    CHECK(f.onDestroy == nullptr);
}

TEST_CASE("Content: Save as while a preset is being loaded suggests no name", "[ui][window][preset]") // the old one is still marked
{
    ChangingRig f;
    f.onNotify = [&] { f.w.saveAs(); };
    f.choose("B");
    CHECK(f.ui.title == "Save preset");
    CHECK(f.ui.initial.isEmpty());
    f.ui.answer("Copy");
    CHECK(typesIn(f.store.loadPreset("Copy")) == juce::StringArray { "slow", "eq", "gain" });
    CHECK(f.w.current == "B");
}

TEST_CASE("Content: Export suggests and writes the name of the preset in the chain", "[ui][window][preset]")
{
    ChangingRig f;
    const auto exported = [&]
    {
        REQUIRE(f.ui.choose);
        const auto file = f.dir.getChildFile("out.json");
        f.ui.choose(file);
        juce::FileInputStream in(file);
        return readPreset(in);
    };
    SECTION("no name while a preset is being loaded") // the old one is still marked
    {
        f.onNotify = [&] { f.w.exportPreset(); };
        f.choose("B");
        CHECK(f.ui.suggested == "Preset.json");
        const auto preset = exported();
        CHECK(preset.name == "Preset");
        CHECK(typesIn(preset.tree).size() == 3); // B; an import makes its own type id for the plugin
    }
    SECTION("the one loaded while a removed plugin closes")
    {
        f.c.remove(f.c.entryId(0));
        f.onDestroy = [&] { f.choose("A"); };
        f.w.exportPreset();
        CHECK(f.w.current == "A");
        CHECK(f.ui.suggested == "A.json");
        const auto preset = exported();
        CHECK(preset.name == "A");
        CHECK(typesIn(preset.tree) == juce::StringArray { "gate" });
    }
    CHECK(f.ui.errors.isEmpty());
}
