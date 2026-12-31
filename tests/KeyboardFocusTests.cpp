// The ring of a control that has the keyboard focus (#124), Tab in the main window (#126) and Space (#133) and the focus after an action (#135), with real focus, Tab and clicks in an off-screen window.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "ContentFixture.h"
#include "KeyboardFocusHost.h"
#include "PumpUntil.h"
#include "engine/PlaceholderNode.h"
#include "nodes/GainNode.h"
#include "platform/Keyboard.h"
#include "ui/MicChainLookAndFeel.h"
using namespace micchain;
using namespace micchain::test;

namespace
{
void sealOff(MainWindow::Content& w)
{
    // Nothing a test presses may reach outside: no browser, System Settings, dialog, file chooser, download or plugin scan.
    w.inspector.openUrl = [](const juce::URL&) { FAIL_CHECK("opened a link"); return false; };
    w.showError = [](const juce::String&) { FAIL_CHECK("showed an error"); };
    w.askText = [](auto&&...) { FAIL_CHECK("opened a text dialog"); };
    w.confirm = [](auto&&...) { FAIL_CHECK("opened a question"); };
    w.chooseFile = [](auto&&...) { FAIL_CHECK("opened a file chooser"); };
    w.loadLink = [](auto&&...) { FAIL_CHECK("loaded a link"); };
    w.addPanel.onScan = [] { FAIL_CHECK("started a plugin scan"); };
}
struct FocusFix
{
    // Dropdown menus open inside the off-screen window, never on the screen.
    struct Look : MicChainLookAndFeel
    {
        juce::Component* menuParent = nullptr;
        juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox& b, juce::Label& l) override
        {
            REQUIRE(menuParent != nullptr);
            return MicChainLookAndFeel::getOptionsForComboBoxPopupMenu(b, l).withParentComponent(menuParent);
        }
    } look;
    juce::AudioPluginFormatManager formats;
    ContentRig f;
    std::unique_ptr<KeyboardFocusHost> host;

    FocusFix() { juce::LookAndFeel::setDefaultLookAndFeel(&look); }
    ~FocusFix()
    {
        if (f.content != nullptr) f.content->header.pollModel = nullptr; // its captures may be gone, and a timer calls it
        juce::PopupMenu::dismissAllActiveMenus();
        KeyboardFocusHost::settle();
        look.menuParent = nullptr;
        host.reset();
        f.content.reset();
        KeyboardFocusHost::settle(); // the ring of the last control
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
        theme::setCurrent(theme::light());
    }
    MainWindow::Content& build()
    {
        auto& w = f.build();
        sealOff(w);
        host = std::make_unique<KeyboardFocusHost>(w);
        look.menuParent = host.get();
        return w;
    }
};
HeaderBar::Model modelWithDevices()
{
    HeaderBar::Model m;
    m.devices = { { "mic", "Test mic", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 }, { "hp", "External Headphones", 0, 2 } };
    m.micUid = "mic"; m.sinkUid = "bh"; m.monitorUid = "hp";
    return m;
}
// Every visible button and dropdown under c that Tab can reach, except the tile buttons, which paint their own ring.
void collect(juce::Component& c, std::vector<juce::Component*>& out)
{
    for (auto* child : c.getChildren())
    {
        if (!child->isVisible()) continue;
        const bool control = dynamic_cast<juce::Button*>(child) != nullptr || dynamic_cast<juce::ComboBox*>(child) != nullptr;
        if (control && child->getWantsKeyboardFocus() && dynamic_cast<IconButton*>(child) == nullptr) out.push_back(child);
        collect(*child, out);
    }
}
juce::String nameOf(juce::Component& c)
{
    if (auto* b = dynamic_cast<juce::Button*>(&c)) return "button \"" + b->getButtonText() + "\" " + b->getTitle();
    return "dropdown " + c.getTitle() + c.getComponentID();
}
}

TEST_CASE("keyboard focus: a checkbox reached with Tab has a ring until the focus moves on, in both themes (#124)", "[ui][focus]")
{
    FocusFix x;
    x.f.c.insert(0, "gain");
    auto& w = x.build();
    w.select(x.f.c.entryId(0));
    auto* invert = w.inspector.control("invert");
    REQUIRE(invert != nullptr);
    for (auto* p : { &theme::light(), &theme::dark() })
    {
        x.look.applyPalette(*p);
        x.host->sendLookAndFeelChange();
        for (auto* c : std::initializer_list<juce::Component*> { &w.canvas.processingToggle, &w.muteToggle, invert })
        {
            INFO(nameOf(*c));
            REQUIRE(x.host->tabTo(w.canvas.sourceTile()->editButton()));
            const auto bounds = c->getBounds();
            const auto plain = x.host->shot(*c);
            REQUIRE(x.host->tabTo(*c));
            const auto ring = x.host->shot(*c); // 6 px margin: the ring's outer edge is 3 px outside the control
            const int midX = ring.getWidth() / 2, midY = ring.getHeight() / 2;
            for (int i : { 3, 4 })
            {
                CHECK(ring.getPixelAt(midX, i).getARGB() == p->ink);
                CHECK(ring.getPixelAt(midX, ring.getHeight() - 1 - i).getARGB() == p->ink);
                CHECK(ring.getPixelAt(i, midY).getARGB() == p->ink);
                CHECK(ring.getPixelAt(ring.getWidth() - 1 - i, midY).getARGB() == p->ink);
            }
            CHECK(ring.getPixelAt(midX, 5).getARGB() == p->surface);
            CHECK(ring.getPixelAt(midX, 2) == plain.getPixelAt(midX, 2)); // nothing outside the ring
            const auto inside = plain.getBounds().reduced(8); // without the control's corners, which the ring's round ones touch
            CHECK(sameImage(ring.getClippedImage(inside), plain.getClippedImage(inside))); // the control itself is untouched
            CHECK(c->getBounds() == bounds);

            x.host->peer().press(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier);
            REQUIRE_FALSE(c->hasKeyboardFocus(true));
            CHECK(sameImage(x.host->shot(*c), plain));
        }
    }
}

TEST_CASE("keyboard focus: Return switches the focused checkbox", "[ui][focus]")
{
    FocusFix x;
    auto& w = x.build();
    REQUIRE(x.host->tabTo(w.muteToggle));
    x.host->peer().press(juce::KeyPress::returnKey);
    CHECK(pumpUntil([&] { return w.muteToggle.getToggleState(); }));
}

TEST_CASE("keyboard focus: a click works, shows no ring and does not take the focus (#124)", "[ui][focus]")
{
    FocusFix x;
    x.f.c.insert(0, "gain");
    auto& w = x.build();
    w.select(x.f.c.entryId(0));
    auto& peer = x.host->peer();

    const auto plain = x.host->shot(w.muteToggle);
    peer.click(w.muteToggle);
    CHECK(w.muteToggle.getToggleState());
    CHECK_FALSE(w.muteToggle.hasKeyboardFocus(true));
    peer.click(w.muteToggle);
    CHECK_FALSE(w.muteToggle.getToggleState());
    peer.click(*x.host, {}); // the mouse leaves the checkbox
    CHECK(sameImage(x.host->shot(w.muteToggle), plain));

    auto& invert = dynamic_cast<juce::ToggleButton&>(*w.inspector.control("invert"));
    peer.click(invert);
    CHECK(invert.getToggleState());
    CHECK_FALSE(invert.hasKeyboardFocus(true));

    peer.click(w.canvas.addButton);
    CHECK(w.screen == MainWindow::Screen::addChain);
    CHECK_FALSE(w.canvas.addButton.hasKeyboardFocus(true));

    // a dropdown: its label covers most of it
    w.select(NodeCanvas::sourceEntryId);
    w.setModel(modelWithDevices());
    auto& box = w.inspector.listenBox();
    peer.click(box, { 20, box.getHeight() / 2 });
    CHECK(box.isPopupActive());
    CHECK_FALSE(box.hasKeyboardFocus(true));
    juce::PopupMenu::dismissAllActiveMenus();
    CHECK(pumpUntil([&] { return !box.isPopupActive(); }));
    CHECK_FALSE(box.hasKeyboardFocus(true));

    peer.click(w.inspector, { w.inspector.getWidth() / 2, w.inspector.getHeight() - 20 }); // empty space
    std::vector<juce::Component*> controls;
    collect(w, controls);
    for (auto* c : controls) { INFO(nameOf(*c)); CHECK_FALSE(c->hasKeyboardFocus(true)); }
}

TEST_CASE("keyboard focus: a click on a control still commits the value being typed (#124)", "[ui][focus]")
{
    FocusFix x;
    const auto id = x.f.c.insert(0, "gain");
    auto& w = x.build();
    w.select(id);
    auto* slider = dynamic_cast<juce::Slider*>(w.inspector.control("gain"));
    REQUIRE(slider != nullptr);
    juce::Label* field = nullptr;
    for (auto* c : slider->getChildren()) if (auto* l = dynamic_cast<juce::Label*>(c)) field = l;
    REQUIRE(field != nullptr);
    field->showEditor();
    REQUIRE(field->getCurrentTextEditor() != nullptr);
    field->getCurrentTextEditor()->setText("-7");
    x.host->peer().click(w.muteToggle);
    CHECK_FALSE(field->isBeingEdited());
    CHECK(slider->getValue() == Catch::Approx(-7.0));
    CHECK(w.muteToggle.getToggleState());
    CHECK_FALSE(w.muteToggle.hasKeyboardFocus(true));

    // The screen goes away with the focused field in it: the focus JUCE hands on shows no ring.
    field->showEditor();
    x.host->peer().click(w.canvas.addButton);
    x.host->settle();
    CHECK(w.screen == MainWindow::Screen::addChain);
    std::vector<juce::Component*> controls;
    collect(w, controls);
    for (auto* c : controls) { INFO(nameOf(*c)); CHECK_FALSE(c->hasKeyboardFocus(true)); }
}

TEST_CASE("keyboard focus: no ring when the clicked testing level disappears (#124)", "[ui][focus]")
{
    FocusFix x;
    auto& w = x.build();
    w.select(NodeCanvas::sinkEntryId);
    auto m = modelWithDevices();
    w.setModel(m);
    const auto plain = x.host->shot(w.inspector.outputBox());
    auto& level = w.inspector.monitorLevel();
    juce::Label* field = nullptr;
    for (auto* c : level.getChildren()) if (auto* l = dynamic_cast<juce::Label*>(c)) field = l;
    REQUIRE(field != nullptr);
    for (int variant : { 0, 1, 2 }) // clicked only, a value typed, a value typed and Return
    {
        INFO("variant " << variant);
        x.host->peer().click(*field);
        REQUIRE(level.hasKeyboardFocus(true));
        REQUIRE(field->getCurrentTextEditor() != nullptr);
        if (variant > 0) field->getCurrentTextEditor()->setText("-12");
        if (variant == 2) x.host->peer().press(juce::KeyPress::returnKey);
        m.monitorUid = {}; // None is chosen, or the headphones are unplugged
        w.setModel(m);
        CHECK_FALSE(level.isVisible());
        CHECK(juce::Component::getCurrentlyFocusedComponent() == nullptr);
        CHECK(sameImage(x.host->shot(w.inspector.outputBox()), plain));
        m.monitorUid = "hp";
        w.setModel(m);
        REQUIRE(level.isVisible());
    }
}

TEST_CASE("keyboard focus: arrow keys change a focused dropdown and Return opens its menu", "[ui][focus]")
{
    FocusFix x;
    auto& w = x.build();
    w.select(NodeCanvas::sinkEntryId);
    w.setModel(modelWithDevices());
    auto& box = w.inspector.bufferBox();
    const auto plain = x.host->shot(box);
    REQUIRE(x.host->tabTo(box));
    CHECK_FALSE(sameImage(x.host->shot(box), plain));
    REQUIRE(box.getSelectedId() == 1);
    x.host->peer().press(juce::KeyPress::downKey);
    CHECK(box.getSelectedId() == 2);
    x.host->peer().press(juce::KeyPress::returnKey);
    CHECK(box.isPopupActive());
}

TEST_CASE("keyboard focus: a resting ring is not redrawn (#124)", "[ui][focus]")
{
    FocusFix x;
    auto& w = x.build();
    const auto m = modelWithDevices();
    w.setModel(m);
    REQUIRE(x.host->tabTo(w.muteToggle));
    x.host->settle();
    const auto area = w.muteToggle.getBounds().expanded(theme::focusRingOutset);
    auto& repainted = x.host->peer().repainted;
    CHECK(repainted.intersectsRectangle(area));
    repainted.clear();
    for (int i = 0; i < 5; ++i) { w.setModel(m); x.host->settle(); } // what the 30 Hz timer and the model poll do
    CHECK_FALSE(repainted.intersectsRectangle(area));
}

namespace
{
// Shows every screen with every control and calls visit() on each. Returns the button of the plugin group it opened at the end.
juce::Button* visitScreens(FocusFix& x, const std::function<void()>& visit)
{
    x.f.addPlugin("AUFilter", "Apple");
    x.f.r.setFallback(makePluginFallback(x.f.known, x.formats));
    juce::ValueTree missing("Plugin");
    missing.setProperty("description", "<PLUGIN name=\"Gone\"/>", nullptr);
    std::vector<ChainController::EntrySpec> chain;
    for (auto& id : x.f.r.ids()) if (!id.startsWith("plugin:")) chain.push_back({ id, false, {} });
    chain.push_back({ "plugin:AudioUnit-nosuch-deadbeef-appl", false, missing });
    x.f.c.loadEntries(chain);
    auto& w = x.build();
    auto m = modelWithDevices();
    m.micAccess = mac::MicAccess::denied;
    m.status = micGate(m.micAccess).status;
    m.blackHoleInstalled = false;
    w.header.pollModel = [&w, m] { w.setModel(m); return m; };
    w.header.refresh();

    const auto count = [&w] { std::vector<juce::Component*> controls; collect(w, controls); return controls.size(); };
    visit();
    std::vector<ChainController::EntryId> screens { NodeCanvas::sourceEntryId, NodeCanvas::sinkEntryId };
    for (int i = 0; i < x.f.c.size(); ++i) screens.push_back(x.f.c.entryId(i));
    for (auto id : screens) { w.select(id); visit(); }
    w.select(NodeCanvas::addChainEntryId);
    visit();
    const auto collapsed = count();
    auto* group = w.addPanel.groupButton("Apple");
    REQUIRE(group != nullptr);
    group->onClick();
    CHECK(count() == collapsed + 1);
    visit();
    return group;
}
}

TEST_CASE("keyboard focus: every button and dropdown of every screen has a ring that is not cut off (#124)", "[ui][focus]")
{
    FocusFix x;
    std::set<juce::Component*> seen;
    auto* group = visitScreens(x, [&]
    {
        std::vector<juce::Component*> controls;
        collect(*x.f.content, controls);
        for (auto* c : controls)
        {
            INFO(nameOf(*c));
            CHECK(c->hasFocusOutline());
            CHECK_FALSE(c->getMouseClickGrabsKeyboardFocus());
            CHECK(c->getParentComponent()->getLocalBounds().contains(c->getBounds().expanded(theme::focusRingOutset)));
            seen.insert(c);
        }
    });
    auto& w = *x.f.content;
    for (auto* c : std::initializer_list<juce::Component*> { &w.muteToggle, &w.canvas.processingToggle, &w.canvas.presetsBox, &w.canvas.addButton,
             &w.inspector.micBox(), &w.inspector.listenBox(), &w.inspector.micSettingsButton(), &w.inspector.outputBox(), &w.inspector.channelBox(),
             &w.inspector.bufferBox(), &w.inspector.monitorBox(), &w.inspector.blackHoleButton(), &w.inspector.retryButton(), group })
    {
        INFO(nameOf(*c));
        CHECK(seen.count(c) == 1); // the screens above showed it
    }
}

TEST_CASE("keyboard focus: the buttons of dialogs have a ring (#124)", "[ui][focus]")
{
    MicChainLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const struct Restore { ~Restore() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } restore;
    // made, never shown
    const auto text = MainWindow::Content::makeTextDialog("Save preset", "Preset name:", "Voice", "Save");
    const std::unique_ptr<juce::AlertWindow> question(look.createAlertWindow("MicChain", "Delete?", "Yes", "Cancel", {},
                                                                             juce::MessageBoxIconType::QuestionIcon, 2, nullptr));
    for (auto* dialog : { text.get(), question.get() })
    {
        CHECK_FALSE(dialog->isVisible());
        REQUIRE(dialog->getNumButtons() == 2);
        for (int i = 0; i < 2; ++i)
        {
            CHECK(dialog->getButton(i)->hasFocusOutline());
            CHECK_FALSE(dialog->getButton(i)->getMouseClickGrabsKeyboardFocus());
            CHECK(dialog->getLocalBounds().contains(dialog->getButton(i)->getBounds().expanded(theme::focusRingOutset)));
        }
    }
}

namespace
{
// An off-screen window that follows the focus calls of JUCE's macOS peer, for tests that change windows: one window of the app is
// the key window, and JUCE's focus moves with it. At most one test uses it at a time.
struct MacPeer : OffscreenPeer
{
    using OffscreenPeer::OffscreenPeer;
    ~MacPeer() override { for (auto* p : { &key, &active, &front }) if (*p == this) *p = nullptr; }
    static inline MacPeer *key = nullptr, *active = nullptr, *front = nullptr; // active: JUCE's currentlyFocusedPeer
    static inline bool appActive = true;

    bool isFocused() const override { return appActive && key == this; }
    void grabFocus() override
    {
        if (!getComponent().isVisible()) return;
        key = this;
        if (active == this) return;
        if (active != nullptr) active->handleFocusLoss();
        active = this;
        handleFocusGain();
    }
    void resign() { if (active == this) { active = nullptr; handleFocusLoss(); } }
    void toFront(bool makeActive) override
    {
        if (!getComponent().isVisible()) return;
        front = this;
        if (makeActive) grabFocus();
        handleBroughtToFront();
    }
    void setVisible(bool v) override { if (!v) { resign(); if (key == this) key = nullptr; } }
    static void leaveApp() { appActive = false; if (active != nullptr) active->resign(); }
    // The key window first, then JUCE's appFocusChanged(), which sets the focus once more.
    static void activateApp()
    {
        appActive = true;
        if (key != nullptr) key->grabFocus();
        if (active == nullptr) return;
        active->handleFocusGain();
        juce::ModalComponentManager::getInstance()->bringModalComponentsToFront();
    }
};
// Another window of MicChain with one text field: a plugin's window, or a dialog if it is modal.
struct MacWindow : juce::Component
{
    explicit MacWindow(bool modal)
    {
        setAccessible(false);
        setSize(200, 40);
        field.setSize(100, 20);
        addAndMakeVisible(field);
        setVisible(true);
        addToDesktop(0);
        if (modal) enterModalState(false);
        field.grabKeyboardFocus();
        REQUIRE(field.hasKeyboardFocus(false));
    }
    ~MacWindow() override { exitModalState(0); removeFromDesktop(); }
    juce::ComponentPeer* createNewPeer(int flags, void*) override { return new MacPeer(*this, flags); }
    juce::TextEditor field;
};
// The real main window as it is right after opening, off-screen: the window itself has the focus. Add chain entries and plugins first.
struct OffscreenWindow
{
    struct Window : MainWindow
    {
        using MainWindow::MainWindow;
        bool likeMac = false;
        juce::ComponentPeer* createNewPeer(int flags, void*) override { return likeMac ? new MacPeer(*this, flags) : new OffscreenPeer(*this, flags); }
    };
    MicChainLookAndFeel look;
    ContentRig& f;
    std::unique_ptr<Window> window;

    explicit OffscreenWindow(ContentRig& rig, int height = 720, bool likeMac = false) : f(rig)
    {
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        window = std::make_unique<Window>(f.c, f.r, f.store, f.known, f.scanner, f.dir.getChildFile("plugins.xml"), false);
        sealOff(window->body());
        window->removeFromDesktop(); // the base class constructor made a hidden native window
        window->setAccessible(false);
        window->likeMac = likeMac;
        window->addToDesktop();
        window->setSize(826, height);
        window->setVisible(true);
        window->grabKeyboardFocus();
        REQUIRE(focused() == window.get());
    }
    ~OffscreenWindow()
    {
        window.reset();
        KeyboardFocusHost::settle(); // the ring of the last control
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }
    MainWindow::Content& body() { return window->body(); }
    OffscreenPeer& peer() { return *static_cast<OffscreenPeer*>(window->getPeer()); }
    static juce::Component* focused() { return juce::Component::getCurrentlyFocusedComponent(); }
    void tab(bool forwards = true) { peer().press(juce::KeyPress::tabKey, forwards ? 0 : juce::ModifierKeys::shiftModifier); }
};
// Tabs through the whole window, starting at the window itself: every control once, in JUCE's order, but no scrolling list, and always in view.
void checkRound(OffscreenWindow& x, bool forwards)
{
    INFO((forwards ? "Tab" : "Shift+Tab"));
    x.window->grabKeyboardFocus();
    auto stops = juce::KeyboardFocusTraverser().getAllComponents(x.window.get());
    std::erase_if(stops, [](auto* c) { return dynamic_cast<juce::Viewport*>(c) != nullptr; });
    if (!forwards) std::reverse(stops.begin(), stops.end());
    REQUIRE(stops.size() > 5);
    std::vector<juce::Viewport*> views;
    const std::function<void(juce::Component&)> findViews = [&](juce::Component& c)
    {
        if (auto* v = dynamic_cast<juce::Viewport*>(&c); v != nullptr && v->isShowing()) views.push_back(v);
        for (auto* child : c.getChildren()) findViews(*child);
    };
    findViews(x.body());
    REQUIRE(views.size() == 2);
    int scrolled = 0;
    stops.push_back(stops.front()); // and round again
    for (size_t i = 0; i < stops.size(); ++i)
    {
        INFO("stop " << i);
        std::vector<juce::Rectangle<int>> before;
        for (auto* v : views) before.push_back(v->getViewArea());
        x.tab(forwards);
        auto* now = x.focused();
        REQUIRE(now != nullptr);
        if (dynamic_cast<juce::Label*>(stops[i]) != nullptr) // a value field opens
        {
            auto* editor = dynamic_cast<juce::TextEditor*>(now);
            REQUIRE(editor != nullptr);
            CHECK(editor->getHighlightedText() == editor->getText());
            now = now->getParentComponent();
        }
        REQUIRE(now == stops[i]);
        for (size_t v = 0; v < views.size(); ++v)
        {
            auto* viewed = views[v]->getViewedComponent();
            const auto area = views[v]->getViewArea();
            if (!viewed->isParentOf(now)) { CHECK(area == before[v]); continue; }
            auto* row = now;
            while (row->getParentComponent() != viewed) row = row->getParentComponent();
            CHECK(area.contains(row->getBounds()));
            const auto wanted = row->getBounds().expanded(0, 8).getIntersection(viewed->getLocalBounds());
            CHECK(area.contains(wanted));
            if (before[v].contains(wanted)) CHECK(area == before[v]);
            else ++scrolled;
        }
    }
    CHECK(scrolled > 0); // the lists were too long to show everything
}
}

TEST_CASE("main window: Tab works right after opening (#126)", "[ui][focus]")
{
    ContentRig f;
    f.c.insert(0, "gain");
    OffscreenWindow x(f);
    auto& input = *x.body().canvas.sourceTile();
    CHECK_FALSE(input.hasKeyboardRing());
    x.tab();
    CHECK(x.focused() == &input.editButton());
    CHECK(input.hasKeyboardRing());

    x.window->grabKeyboardFocus();
    CHECK_FALSE(input.hasKeyboardRing());
    x.tab(false);
    CHECK(x.focused() == &x.body().muteToggle);

    juce::Component::unfocusAllComponents(); // as when the focused control disappears
    x.tab();
    CHECK(x.focused() == &input.editButton());

    // other keys still reach the window
    x.window->grabKeyboardFocus();
    const bool on = x.body().canvas.processingToggle.getToggleState();
    x.peer().press(juce::KeyPress('r', {}, 'r'));
    CHECK(x.body().canvas.processingToggle.getToggleState() != on);
}

TEST_CASE("main window: Tab with Control, Option or Command does not enter the window (#126)", "[ui][focus]")
{
    ContentRig f;
    OffscreenWindow x(f);
    auto& input = *x.body().canvas.sourceTile();
    using M = juce::ModifierKeys;
    for (const int mod : { M::ctrlModifier, M::altModifier, M::commandModifier })
        for (const int shift : { 0, (int) M::shiftModifier })
        {
            INFO("modifiers " << (mod | shift));
            x.window->grabKeyboardFocus();
            x.peer().press(juce::KeyPress::tabKey, mod | shift);
            CHECK(x.focused() == x.window.get());

            // from a control JUCE moves the focus with any modifier, as before
            x.tab();
            REQUIRE(x.focused() == &input.editButton());
            x.peer().press(juce::KeyPress::tabKey, mod | shift);
            CHECK(x.focused() == (shift != 0 ? (juce::Component*) &x.body().muteToggle : &x.body().canvas.processingToggle));
        }
}

TEST_CASE("main window: Tab stops at every control, never at a list, and scrolls to it (#126)", "[ui][focus]")
{
    ContentRig f;
    const auto eq = f.c.insert(0, "eq");
    for (int i = 1; i <= 8; ++i) f.c.insert(i, "gain");
    for (int i = 0; i < 20; ++i) f.addPlugin("Plugin " + juce::String(i), "Maker " + juce::String(i));
    for (const int height : { 720, 560 })
        for (const auto screen : { eq, NodeCanvas::addChainEntryId })
        {
            INFO("height " << height << ", " << (screen == eq ? "EQ" : "Add Chain"));
            OffscreenWindow x(f, height);
            x.body().select(screen);
            checkRound(x, true);
            checkRound(x, false);
        }
}

TEST_CASE("main window: only Tab scrolls to the focus (#126)", "[ui][focus]")
{
    ContentRig f;
    for (int i = 0; i < 9; ++i) f.c.insert(i, "gain");
    OffscreenWindow x(f);
    auto& canvas = x.body().canvas;
    auto& list = canvas.chainView();
    auto* first = canvas.tileForEntry(f.c.entryId(0));
    for (int i = 0; i < 20 && x.focused() != &first->editButton(); ++i) x.tab();
    REQUIRE(x.focused() == &first->editButton());
    CHECK(first->hasKeyboardRing());

    // back from another app, with the focused button scrolled out of view
    list.setViewPosition(0, 150);
    x.peer().focused = false;
    x.peer().handleFocusLoss();
    x.peer().focused = true;
    x.peer().handleFocusGain();
    CHECK(x.focused() == &first->editButton());
    CHECK(list.getViewPositionY() == 150);

    // the arrow keys scroll the list and leave the focus alone
    x.peer().press(juce::KeyPress::downKey);
    CHECK(pumpUntil([&] { return list.getViewPositionY() > 150; }));
    CHECK(x.focused() == &first->editButton());

    // a click on a tile that is cut off
    auto* second = canvas.tileForEntry(f.c.entryId(1));
    list.setViewPosition(0, second->bypassButton().getBounds().getY() + second->getY());
    const int y = list.getViewPositionY();
    REQUIRE(y > second->getY());
    x.peer().click(second->bypassButton());
    CHECK(second->isBypassed());
    CHECK(list.getViewPositionY() == y);
    CHECK_FALSE(second->hasKeyboardRing());
}

TEST_CASE("main window: after a click on the settings' scroll bar the arrow keys scroll and change no value (#126)", "[ui][focus]")
{
    ContentRig f;
    const auto id = f.c.insert(0, "eq");
    OffscreenWindow x(f, 560);
    x.body().select(id);
    juce::Viewport* view = nullptr;
    std::vector<std::pair<juce::Slider*, double>> values;
    for (auto* p : f.c.liveNode(id)->getParameters())
        if (auto* s = dynamic_cast<juce::Slider*>(x.body().inspector.control(dynamic_cast<juce::AudioProcessorParameterWithID&>(*p).paramID)))
        {
            values.push_back({ s, s->getValue() });
            view = s->findParentComponentOfClass<juce::Viewport>();
        }
    REQUIRE(view != nullptr);
    REQUIRE(view->getVerticalScrollBar().isVisible());
    x.peer().click(view->getVerticalScrollBar());
    KeyboardFocusHost::settle();
    view->setViewPosition(0, 0);
    KeyboardFocusHost::settle();
    x.peer().press(juce::KeyPress::downKey);
    CHECK(pumpUntil([&] { return view->getViewPositionY() > 0; }));
    for (auto& [s, value] : values) CHECK(s->getValue() == value);
}

namespace
{
const juce::KeyPress space(juce::KeyPress::spaceKey, {}, ' ');
// The key presses that arrive while a key is held down.
struct Held
{
    Held() { theme::isKeyRepeat = [] { return true; }; }
    ~Held() { theme::isKeyRepeat = platform::isKeyRepeat; }
};
// Counts what a control does when it is pressed, instead of doing it.
struct PressCounter
{
    explicit PressCounter(juce::Component& c) : button(dynamic_cast<juce::Button*>(&c)), menu(dynamic_cast<MenuBox*>(&c)), box(dynamic_cast<juce::ComboBox*>(&c))
    {
        if (button != nullptr) { action = std::exchange(button->onClick, [this] { ++clicks; }); on = button->getToggleState(); }
        if (menu != nullptr) action = std::exchange(menu->onShowMenu, [this] { ++clicks; });
    }
    ~PressCounter()
    {
        if (button != nullptr) { button->onClick = action; button->setToggleState(on, juce::dontSendNotification); }
        if (menu != nullptr) { menu->onShowMenu = action; menu->hidePopup(); }
        else if (box != nullptr) { KeyboardFocusHost::settle(); juce::PopupMenu::dismissAllActiveMenus(); CHECK(pumpUntil([this] { return !box->isPopupActive(); })); }
    }
    int count()
    {
        if (box != nullptr && menu == nullptr) return box->isPopupActive(); // before settle(): JUCE closes menus while another app is in front
        KeyboardFocusHost::settle();
        return clicks;
    }
    juce::Button* button;
    MenuBox* menu;
    juce::ComboBox* box;
    std::function<void()> action;
    int clicks = 0;
    bool on = false;
};
// Space on the focused control: nothing with a modifier or while held, else one press.
void checkSpace(OffscreenPeer& peer, juce::Component& c)
{
    PressCounter presses(c);
    using M = juce::ModifierKeys;
    for (int mod : std::initializer_list<int> { M::shiftModifier, M::ctrlModifier, M::altModifier, M::commandModifier, M::ctrlModifier | M::altModifier })
        CHECK_FALSE(peer.press(juce::KeyPress::spaceKey, mod));
    {
        const Held held;
        CHECK(peer.press(space));
    }
    CHECK(presses.count() == 0);
    CHECK(peer.press(space));
    CHECK(presses.count() == 1);
}
}

TEST_CASE("keyboard focus: Space presses every button, checkbox and dropdown of every screen once (#133)", "[ui][focus]")
{
    FocusFix x;
    std::set<std::pair<juce::Component*, juce::String>> pressed; // with the name: a new screen may reuse the address of an old control
    visitScreens(x, [&]
    {
        std::vector<juce::Component*> controls;
        collect(*x.f.content, controls);
        for (auto* c : controls)
        {
            if (!c->isEnabled() || !pressed.insert({ c, nameOf(*c) }).second) continue;
            INFO(nameOf(*c));
            REQUIRE(x.host->tabTo(*c));
            checkSpace(x.host->peer(), *c);
        }
    });
    CHECK(pressed.size() > 20);
}

TEST_CASE("keyboard focus: a held Space switches a checkbox once and leaves an opened menu open (#133)", "[ui][focus]")
{
    FocusFix x;
    auto& w = x.build();
    w.select(NodeCanvas::sinkEntryId);
    w.setModel(modelWithDevices());
    auto& peer = x.host->peer();
    REQUIRE(x.host->tabTo(w.muteToggle));
    peer.press(space);
    CHECK(pumpUntil([&] { return w.muteToggle.getToggleState(); }));
    {
        const Held held;
        for (int i = 0; i < 5; ++i) { peer.press(space); x.host->settle(); }
    }
    CHECK(w.muteToggle.getToggleState());

    auto& box = w.inspector.bufferBox();
    REQUIRE(x.host->tabTo(box));
    REQUIRE(box.getSelectedId() == 1);
    const auto openMenu = [] { return juce::Component::getCurrentlyModalComponent(); };
    peer.press(space);
    bool done = false;
    // JUCE opens the menu with a message, so this runs right after it. A moment later JUCE closes it if another app is in front.
    juce::MessageManager::callAsync([&]
    {
        auto* menu = openMenu();
        CHECK(menu != nullptr);
        {
            const Held held;
            for (int i = 0; i < 5; ++i) CHECK(peer.press(space));
        }
        CHECK(openMenu() == menu);
        // a new key press chooses in the menu, as before
        peer.press(juce::KeyPress::downKey);
        CHECK(peer.press(space));
        CHECK(openMenu() == nullptr);
        done = true;
    });
    REQUIRE(pumpUntil([&] { return done; }));
    CHECK(pumpUntil([&] { return !box.isPopupActive(); }));
    CHECK(pumpUntil([&] { return box.getSelectedId() == 2; }));
}

TEST_CASE("keyboard focus: Space presses the focused button of a dialog and types in its text field (#133)", "[ui][focus]")
{
    MicChainLookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    const struct Restore { ~Restore() { KeyboardFocusHost::settle(); juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } } restore;
    const auto text = MainWindow::Content::makeTextDialog("Save preset", "Preset name:", "Voice", "Save");
    const std::unique_ptr<juce::AlertWindow> question(look.createAlertWindow("MicChain", "Delete?", "Yes", "Cancel", {},
                                                                             juce::MessageBoxIconType::QuestionIcon, 2, nullptr));
    for (auto* dialog : { text.get(), question.get() })
    {
        juce::Component parent; // first a child, then visible: never a window on the screen
        parent.setSize(dialog->getWidth(), dialog->getHeight());
        parent.addChildComponent(dialog);
        dialog->setTopLeftPosition(0, 0);
        dialog->setVisible(true);
        KeyboardFocusHost host(parent);
        for (int i = 0; i < 2; ++i)
        {
            INFO(dialog->getButton(i)->getButtonText());
            PressCounter other(*dialog->getButton(1 - i));
            REQUIRE(host.tabTo(*dialog->getButton(i)));
            checkSpace(host.peer(), *dialog->getButton(i));
            CHECK(other.count() == 0);
        }
        if (auto* editor = dialog->getTextEditor("text"))
        {
            PressCounter save(*dialog->getButton(0)), cancel(*dialog->getButton(1));
            editor->grabKeyboardFocus();
            editor->moveCaretToEnd();
            CHECK(host.peer().press(space));
            CHECK(editor->getText() == "Voice ");
            CHECK(save.count() + cancel.count() == 0);
        }
        parent.removeChildComponent(dialog);
    }
}

TEST_CASE("keyboard focus: Space in a value field presses nothing, also after Return (#133)", "[ui][focus]")
{
    FocusFix x;
    auto& w = x.build();
    w.select(NodeCanvas::sinkEntryId);
    w.setModel(modelWithDevices());
    auto& level = w.inspector.monitorLevel();
    juce::Label* field = nullptr;
    for (auto* c : level.getChildren()) if (auto* l = dynamic_cast<juce::Label*>(c)) field = l;
    REQUIRE(field != nullptr);
    std::vector<juce::Component*> controls;
    collect(w, controls);
    std::vector<std::unique_ptr<PressCounter>> counters;
    for (auto* c : controls) counters.push_back(std::make_unique<PressCounter>(*c));

    x.host->peer().click(*field);
    auto* editor = field->getCurrentTextEditor();
    REQUIRE(editor != nullptr);
    editor->setText("-12");
    editor->moveCaretToEnd();
    CHECK(x.host->peer().press(space));
    CHECK(editor->getText() == "-12 ");
    x.host->peer().press(juce::KeyPress::returnKey);
    CHECK(pumpUntil([&] { return !field->isBeingEdited(); }));
    CHECK(level.getValue() == Catch::Approx(-12.0));
    x.host->peer().press(space);
    CHECK(level.getValue() == Catch::Approx(-12.0));
    for (auto& c : counters) CHECK(c->count() == 0);
}

TEST_CASE("keyboard focus: Space presses a tile button that shows its ring, once (#133)", "[ui][focus]")
{
    FocusFix x;
    std::vector<ChainController::EntryId> ids;
    for (int i = 0; i < 3; ++i) ids.push_back(x.f.c.insert(i, "gain"));
    auto& w = x.build();
    auto& peer = x.host->peer();
    const auto hold = [&]
    {
        const Held held;
        for (int i = 0; i < 5; ++i) { peer.press(space); x.host->settle(); }
    };
    auto* tile = w.canvas.tileForEntry(ids[0]);
    REQUIRE(x.host->tabTo(tile->bypassButton()));
    peer.press(juce::KeyPress::spaceKey, juce::ModifierKeys::shiftModifier);
    x.host->settle();
    CHECK_FALSE(tile->isBypassed());
    peer.press(space);
    CHECK(pumpUntil([&] { return tile->isBypassed(); }));
    hold();
    CHECK(tile->isBypassed());

    // the focus without a ring, as after a node was removed with the mouse
    REQUIRE(x.host->tabTo(tile->removeButton()));
    dynamic_cast<IconButton&>(tile->removeButton()).forgetKeyboardFocus();
    REQUIRE(tile->removeButton().hasKeyboardFocus(false));
    CHECK_FALSE(peer.press(space));
    x.host->settle();
    CHECK(x.f.c.size() == 3);

    REQUIRE(x.host->tabTo(tile->removeButton()));
    peer.press(space);
    CHECK(pumpUntil([&] { return x.f.c.size() == 2; }));
    hold();
    CHECK(x.f.c.size() == 2);
    CHECK(x.f.c.indexOf(ids[0]) < 0);
    CHECK(w.canvas.tileForEntry(ids[1])->hasKeyboardRing()); // as with Return

    REQUIRE(x.host->tabTo(w.canvas.tileForEntry(ids[1])->editButton()));
    peer.press(space);
    CHECK(pumpUntil([&] { return w.canvas.selectedEntry() == ids[1]; }));
}

namespace
{
juce::Component* focused() { return juce::Component::getCurrentlyFocusedComponent(); }
void pressReturn(OffscreenPeer& peer)
{
    peer.press(juce::KeyPress::returnKey);
    KeyboardFocusHost::settle(); // JUCE runs the click with a message
}
void click(OffscreenPeer& peer, juce::Component& c)
{
    peer.click(c);
    KeyboardFocusHost::settle();
}
void checkNoRing(MainWindow::Content& w)
{
    for (int i = 0; i < w.canvas.numNodeTiles(); ++i) CHECK_FALSE(w.canvas.nodeTile(i)->hasKeyboardRing());
    CHECK_FALSE(w.canvas.sourceTile()->hasKeyboardRing());
    CHECK_FALSE(w.canvas.sinkTile()->hasKeyboardRing());
    std::vector<juce::Component*> controls;
    collect(w, controls);
    for (auto* c : controls) { INFO(nameOf(*c)); CHECK_FALSE(c->hasKeyboardFocus(true)); }
}
}

TEST_CASE("keyboard focus: a node added with the keyboard gets the focus (#135)", "[ui][focus]")
{
    FocusFix x;
    x.f.addPlugin("AUFilter", "Apple");
    x.f.c.insert(0, "eq");
    auto& w = x.build();
    for (const auto* name : { "+ Gain", "+ AUFilter" })
    {
        INFO(name);
        w.select(NodeCanvas::addChainEntryId);
        if (!w.addPanel.isExpanded("Apple")) w.addPanel.groupButton("Apple")->onClick();
        REQUIRE(x.host->tabTo(*w.addPanel.itemButton(name)));
        const int before = x.f.c.size();
        const auto focusTile = w.canvas.focusTile;
        w.canvas.focusTile = [&](NodeTile& t) { CHECK_FALSE(w.editors.isOpen(t.getEntryId())); focusTile(t); }; // or the tile would cover the plugin's window
        pressReturn(x.host->peer());
        w.canvas.focusTile = focusTile;
        CHECK(w.editors.numOpen() == (juce::String(name) == "+ AUFilter" ? 1 : 0));
        REQUIRE(x.f.c.size() == before + 1);
        auto* tile = w.canvas.nodeTile(before);
        CHECK(w.canvas.selectedEntry() == tile->getEntryId());
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
        x.host->peer().press(juce::KeyPress::tabKey);
        CHECK(focused() == &tile->removeButton());
    }
}

TEST_CASE("keyboard focus: Try again leads to the tile of the plugin, loaded or not (#135)", "[ui][focus]")
{
    FocusFix x;
    int loads = 0;
    x.f.r.registerNode("plugin:late", "Late", [&]() -> std::unique_ptr<NodeBase>
    {
        if (++loads < 3) return std::make_unique<PlaceholderNode>("plugin:late", "Not found", "Late");
        return std::make_unique<micchain::GainNode>();
    });
    x.f.c.insert(0, "gain");
    const auto id = x.f.c.insert(1, "plugin:late");
    auto& w = x.build();
    w.select(id);
    for (const bool missing : { true, false })
    {
        INFO("missing " << missing);
        REQUIRE(x.host->tabTo(w.inspector.retryButton()));
        pressReturn(x.host->peer());
        auto* tile = w.canvas.tileForEntry(id);
        REQUIRE(tile != nullptr);
        CHECK(tile->isMissing() == missing);
        CHECK(tile->getDisplayName() == (missing ? "Missing: Late" : "Late"));
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
    }
    auto* tile = w.canvas.tileForEntry(id);
    loads = 0;
    x.f.c.insert(0, "gain"); // loads every node again: this one fails now
    CHECK(tile == w.canvas.tileForEntry(id));
    CHECK(tile->getDisplayName() == "Missing: Late");
    CHECK(tile->isSelected());
    CHECK(focused() == &tile->editButton());
    CHECK(tile->hasKeyboardRing());
    loads = 0;
    REQUIRE(x.host->tabTo(w.inspector.retryButton()));
    x.f.c.insert(0, "gain"); // still missing: the screen is not rebuilt (#152)
    CHECK(focused() == &w.inspector.retryButton());
    REQUIRE(x.host->tabTo(tile->editButton()));
    for (const bool onRetry : { false, true })
    {
        INFO("focus on Try again " << onRetry);
        loads = 0;
        x.f.c.insert(0, "gain");
        REQUIRE(x.host->tabTo(onRetry ? (juce::Component&) w.inspector.retryButton() : tile->editButton()));
        loads = 2;
        x.f.c.insert(0, "gain"); // loads now: the button goes away, the tile keeps or gets the focus (#152)
        CHECK(w.inspector.retryButton().getParentComponent() == nullptr);
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
    }
}

TEST_CASE("main window: the focus reaches the new node when its plugin opens a window while it loads (#135)", "[ui][focus]")
{
    ContentRig f;
    juce::TextEditor editor;
    editor.setSize(100, 20);
    std::unique_ptr<KeyboardFocusHost> dialog;
    std::function<void()> whileLoading;
    f.r.registerNode("slow", "Slow", [&]
    {
        whileLoading();
        KeyboardFocusHost::settle();
        return std::make_unique<PlaceholderNode>("slow");
    });
    OffscreenWindow x(f);
    auto& w = x.body();
    const auto leaveWindow = [&] { x.peer().focused = false; x.peer().handleFocusLoss(); };
    const auto returnToWindow = [&] { x.peer().focused = true; x.peer().handleFocusGain(); };
    const auto openDialog = [&]
    {
        leaveWindow();
        dialog = std::make_unique<KeyboardFocusHost>(editor);
        editor.grabKeyboardFocus();
        REQUIRE(focused() == &editor);
    };
    const auto closeDialog = [&] { dialog.reset(); returnToWindow(); };
    const auto add = [&]
    {
        w.select(NodeCanvas::addChainEntryId);
        auto* button = w.addPanel.itemButton("+ Slow");
        for (int i = 0; i < 40 && focused() != button; ++i) x.tab();
        REQUIRE(focused() == button);
        pressReturn(x.peer());
        return w.canvas.nodeTile(w.canvas.numNodeTiles() - 1);
    };
    SECTION("closed again")
    {
        whileLoading = [&] { openDialog(); KeyboardFocusHost::settle(); closeDialog(); };
        auto* tile = add();
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
    }
    SECTION("still open: it keeps the focus until it is closed")
    {
        whileLoading = openDialog;
        auto* tile = add();
        CHECK(focused() == &editor);
        CHECK_FALSE(tile->hasKeyboardRing());
        closeDialog();
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
        x.window->grabKeyboardFocus(); // only once
        CHECK(focused() == x.window.get());
    }
    SECTION("another app is in front")
    {
        whileLoading = leaveWindow;
        auto* tile = add();
        CHECK_FALSE(x.peer().focused);
        returnToWindow();
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
    }
    SECTION("the screen was changed in the meantime")
    {
        whileLoading = leaveWindow;
        add();
        w.select(NodeCanvas::sinkEntryId);
        returnToWindow();
        CHECK(focused() == x.window.get());
    }
    SECTION("a scan ends in the meantime")
    {
        whileLoading = [&] { w.addPanel.setScanStatus(false, "Found 0 plugins, 0 failed"); };
        auto* tile = add();
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
    }
    SECTION("the user moves on to another control in the meantime")
    {
        const bool andLeaves = GENERATE(false, true);
        whileLoading = [&]
        {
            for (int i = 0; i < 40 && focused() != &w.muteToggle; ++i) x.tab();
            REQUIRE(focused() == &w.muteToggle);
            if (andLeaves) leaveWindow();
        };
        auto* tile = add();
        CHECK(w.canvas.selectedEntry() == tile->getEntryId());
        if (andLeaves) returnToWindow();
        CHECK(focused() == &w.muteToggle);
        CHECK_FALSE(tile->hasKeyboardRing());
    }
    SECTION("the user moves on in the list, which goes away")
    {
        whileLoading = [&] { x.tab(); CHECK(w.addPanel.isParentOf(focused())); };
        auto* tile = add();
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
    }
    SECTION("Return is pressed again")
    {
        bool again = true;
        whileLoading = [&] { if (std::exchange(again, false)) pressReturn(x.peer()); };
        auto* tile = add();
        REQUIRE_FALSE(again);
        CHECK(w.canvas.selectedEntry() == tile->getEntryId());
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
    }
    SECTION("the window itself has the focus at the end")
    {
        whileLoading = [&] { x.window->grabKeyboardFocus(); REQUIRE(focused() == x.window.get()); };
        auto* tile = add();
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
    }
    SECTION("a menu without the focus is open")
    {
        juce::Component menu;
        whileLoading = [&] { w.addAndMakeVisible(menu); menu.enterModalState(false); };
        auto* tile = add();
        CHECK(menu.isCurrentlyModal());
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
        menu.exitModalState(0);
        KeyboardFocusHost::settle();
    }
    SECTION("Try again fails while another app is in front")
    {
        whileLoading = [] {};
        w.select(f.c.insert(0, "slow"));
        for (int i = 0; i < 40 && focused() != &w.inspector.retryButton(); ++i) x.tab();
        REQUIRE(focused() == &w.inspector.retryButton());
        whileLoading = leaveWindow;
        pressReturn(x.peer());
        returnToWindow();
        auto* tile = w.canvas.nodeTile(0);
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
        x.tab(); // only once
        auto* next = focused();
        leaveWindow();
        returnToWindow();
        CHECK(focused() == next);
        x.window->grabKeyboardFocus();
        CHECK(focused() == x.window.get());
    }
    SECTION("the new node is removed in the meantime")
    {
        whileLoading = [&] { juce::MessageManager::callAsync([&] { if (f.c.size() > 0) f.c.remove(f.c.entryId(0)); }); };
        w.select(NodeCanvas::addChainEntryId);
        auto* button = w.addPanel.itemButton("+ Slow");
        for (int i = 0; i < 40 && focused() != button; ++i) x.tab();
        pressReturn(x.peer());
        KeyboardFocusHost::settle();
        CHECK((focused() == nullptr || focused()->isShowing()));
    }
}

TEST_CASE("keyboard focus: after the only node is removed, + Add Chain has the focus (#135)", "[ui][focus]")
{
    FocusFix x;
    x.f.c.insert(0, "gain");
    auto& w = x.build();
    REQUIRE(x.host->tabTo(w.canvas.nodeTile(0)->removeButton()));
    pressReturn(x.host->peer());
    REQUIRE(x.f.c.size() == 0);
    CHECK(focused() == &w.canvas.addButton);
}

TEST_CASE("main window: removing a node takes no focus from a dialog or a control the user moved to (#135)", "[ui][focus]")
{
    const int nodes = GENERATE(1, 3);
    const int where = GENERATE(0, 1, 2); // a dialog, Mute, another tile
    if (nodes == 1 && where == 2) return;
    INFO(nodes << " nodes, " << where);
    ContentRig f;
    for (int i = 0; i < nodes; ++i) f.c.insert(i, "gain");
    juce::TextEditor editor;
    editor.setSize(100, 20);
    std::unique_ptr<KeyboardFocusHost> dialog;
    OffscreenWindow x(f);
    auto& w = x.body();
    juce::Component* target = where == 0 ? &editor : where == 1 ? (juce::Component*) &w.muteToggle : &w.canvas.nodeTile(2)->editButton();
    auto& remove = w.canvas.nodeTile(0)->removeButton();
    for (int i = 0; i < 40 && focused() != &remove; ++i) x.tab();
    REQUIRE(focused() == &remove);
    struct WhileRemoving : juce::ChangeListener
    {
        std::function<void()> run;
        void changeListenerCallback(juce::ChangeBroadcaster*) override { run(); }
    } listener;
    listener.run = [&]
    {
        if (where == 0)
        {
            x.peer().focused = false;
            x.peer().handleFocusLoss();
            dialog = std::make_unique<KeyboardFocusHost>(editor);
            editor.grabKeyboardFocus();
        }
        else for (int i = 0; i < 60 && focused() != target; ++i) x.tab();
        REQUIRE(focused() == target);
    };
    f.c.addChangeListener(&listener);
    pressReturn(x.peer());
    f.c.removeChangeListener(&listener);
    REQUIRE(f.c.size() == nodes - 1);
    CHECK(focused() == target);
    CHECK(x.peer().focused == (where != 0));
    CHECK_FALSE(w.canvas.addButton.hasKeyboardFocus(false));
}

TEST_CASE("main window: adding, retrying and removing with the mouse moves no focus and shows no ring (#135)", "[ui][focus]")
{
    ContentRig f;
    f.r.registerNode("gone", "Gone", [] { return std::make_unique<PlaceholderNode>("gone"); });
    OffscreenWindow x(f);
    auto& w = x.body();
    w.select(NodeCanvas::addChainEntryId);
    click(x.peer(), *w.addPanel.itemButton("+ Gain"));
    REQUIRE(f.c.size() == 1);
    CHECK(focused() == x.window.get());
    checkNoRing(w);

    click(x.peer(), w.canvas.nodeTile(0)->removeButton());
    REQUIRE(f.c.size() == 0);
    checkNoRing(w);

    // the keyboard is in use, but elsewhere
    auto& addChain = w.canvas.addButton;
    for (int i = 0; i < 40 && focused() != &addChain; ++i) x.tab();
    REQUIRE(focused() == &addChain);
    w.select(NodeCanvas::addChainEntryId);
    click(x.peer(), *w.addPanel.itemButton("+ Gain"));
    REQUIRE(f.c.size() == 1);
    CHECK(focused() == &addChain);
    CHECK_FALSE(w.canvas.nodeTile(0)->hasKeyboardRing());
    f.c.remove(f.c.entryId(0));

    x.window->grabKeyboardFocus();
    w.select(f.c.insert(0, "gone"));
    click(x.peer(), w.inspector.retryButton());
    CHECK(focused() == x.window.get());
    checkNoRing(w);
}

TEST_CASE("keyboard focus: the scan button keeps the focus during a scan and after it (#135)", "[ui][focus]")
{
    FocusFix x;
    auto& w = x.build();
    int scans = 0;
    w.addPanel.onScan = [&] { ++scans; w.addPanel.setScanStatus(true, "Scanning"); };
    w.select(NodeCanvas::addChainEntryId);
    auto& scan = w.addPanel.scanButton();
    for (int round = 1; round <= 2; ++round) // Scan Plugins, then Rescan
    {
        INFO("round " << round);
        if (round == 1) REQUIRE(x.host->tabTo(scan));
        pressReturn(x.host->peer());
        CHECK(scans == round);
        CHECK(focused() == &scan);
        w.addPanel.setScanStatus(true, "Scanning 3/40");
        CHECK(focused() == &scan);
        pressReturn(x.host->peer());
        x.host->peer().press(space);
        x.host->settle();
        click(x.host->peer(), scan);
        CHECK(scans == round);
        CHECK(scan.getButtonText() == "Scanning 3/40");
        x.f.addPlugin("Plugin " + juce::String(round), "Maker");
        w.addPanel.setScanStatus(false, "Found");
        x.host->settle();
        CHECK(focused() == &scan);
        CHECK(scan.getButtonText() == "Rescan");
    }
}

TEST_CASE("keyboard focus: the end of a scan leaves the focus where it is (#135)", "[ui][focus]")
{
    FocusFix x;
    x.f.addPlugin("AUFilter", "Apple");
    auto& w = x.build();
    w.select(NodeCanvas::addChainEntryId);
    w.addPanel.groupButton("Apple")->onClick();
    juce::StringArray changes;
    struct Listener : juce::FocusChangeListener
    {
        juce::StringArray& log;
        explicit Listener(juce::StringArray& l) : log(l) { juce::Desktop::getInstance().addFocusChangeListener(this); }
        ~Listener() override { juce::Desktop::getInstance().removeFocusChangeListener(this); }
        void globalFocusChanged(juce::Component* c) override { log.add(c != nullptr ? nameOf(*c) : "nothing"); }
    };
    const auto scan = [&]
    {
        w.addPanel.setScanStatus(true, "Scanning");
        x.f.addPlugin("New " + juce::String(x.f.known.getNumTypes()), "AAA first"); // everything below moves
        w.addPanel.setScanStatus(false, "Found");
        x.host->settle();
    };
    const std::function<juce::Component*()> buttons[] { [&] { return w.addPanel.itemButton("+ Gain"); },
                                                        [&] { return w.addPanel.itemButton("+ AUFilter"); },
                                                        [&] { return w.addPanel.groupButton("Apple"); } };
    for (auto& button : buttons)
    {
        INFO(nameOf(*button()));
        REQUIRE(x.host->tabTo(*button()));
        x.host->settle(); // the listener hears of this change with a message
        {
            const Listener listener(changes);
            scan();
        }
        CHECK(focused() == button());
        CHECK(button()->isShowing());
        CHECK(changes.isEmpty()); // a screen reader reads every change
        changes.clear();
    }

    // elsewhere in the window, nowhere, and in another window
    REQUIRE(x.host->tabTo(w.muteToggle));
    scan();
    CHECK(focused() == &w.muteToggle);
    juce::Component::unfocusAllComponents();
    scan();
    CHECK(focused() == nullptr);
    juce::TextEditor editor;
    editor.setSize(100, 20);
    {
        KeyboardFocusHost other(editor);
        editor.grabKeyboardFocus();
        scan();
        CHECK(focused() == &editor);
    }

    // another app is in front while the scan ends
    REQUIRE(x.host->tabTo(*w.addPanel.itemButton("+ Gain")));
    x.host->peer().focused = false;
    x.host->peer().handleFocusLoss();
    scan();
    CHECK(focused() == nullptr);
    x.host->peer().focused = true;
    x.host->peer().handleFocusGain();
    CHECK(focused() == w.addPanel.itemButton("+ Gain"));

    // the plugin of the focused button is gone
    REQUIRE(x.host->tabTo(*w.addPanel.itemButton("+ AUFilter")));
    w.addPanel.setScanStatus(true, "Scanning");
    x.f.known.clear();
    w.addPanel.setScanStatus(false, "Found");
    x.host->settle();
    CHECK(w.addPanel.itemButton("+ AUFilter") == nullptr);
    CHECK((focused() == nullptr || focused()->isShowing()));
}

TEST_CASE("main window: a focused plugin row that is in view stays in view when a scan starts and ends (#135)", "[ui][focus]")
{
    ContentRig f;
    for (int i = 0; i < 12; ++i) f.addPlugin("Plug " + juce::String(i), "Maker");
    OffscreenWindow x(f, 560);
    auto& w = x.body();
    w.select(NodeCanvas::addChainEntryId);
    w.addPanel.groupButton("Maker")->onClick();
    auto* view = w.addPanel.scanButton().findParentComponentOfClass<juce::Viewport>();
    const bool background = GENERATE(false, true);
    auto* row = w.addPanel.itemButton("+ Plug 5");
    for (int i = 0; i < 60 && focused() != row; ++i) x.tab();
    REQUIRE(focused() == row);
    const auto inView = [&] { return view->getViewArea().contains(row->getBounds().expanded(theme::focusRingOutset)); };
    const auto scan = [&]
    {
        w.showScanStatus(true, "Scanning");
        w.scanJob.onStatus("Found\nand\nmore"); // not scanning: the end
    };
    if (background) { x.peer().focused = false; x.peer().handleFocusLoss(); }
    view->setViewPosition(0, row->getBottom() + 8 - view->getHeight()); // at the lower edge
    REQUIRE(inView());
    for (int i = 0; i < 8; ++i) f.addPlugin("New " + juce::String(i), "AAA " + juce::String(i));
    scan();
    CHECK(inView());

    // scrolled away on purpose: no jump back
    view->setViewPosition(0, 0);
    REQUIRE_FALSE(inView());
    scan();
    CHECK(view->getViewPositionY() == 0);

    // slow scrolling while the progress is shown is not pulled back
    w.showScanStatus(true, "Scanning");
    const int top = row->getBottom() + 8 - view->getHeight();
    view->setViewPosition(0, top);
    REQUIRE(view->getViewPositionY() == top);
    for (int i = 1; i <= 4; ++i)
    {
        view->setViewPosition(0, top - i);
        w.showScanStatus(true, "Scanning " + juce::String(i) + "/40");
        CHECK(view->getViewPositionY() == top - i);
    }

    // the plugin of the row is gone
    view->setViewPosition(0, row->getY() - 20);
    f.known.clear();
    scan();
    CHECK(w.addPanel.itemButton("+ Plug 5") == nullptr);
}

TEST_CASE("main window: Open gives the focus and its ring back to the last control (#147)", "[ui][focus]")
{
    ContentRig f;
    f.c.insert(0, "gain");
    MacPeer::appActive = true;
    OffscreenWindow x(f, 720, true);
    auto& peer = static_cast<MacPeer&>(x.peer());
    auto& tile = *x.body().canvas.nodeTile(0);
    const auto tabToRemove = [&]
    {
        for (int i = 0; i < 40 && focused() != &tile.removeButton(); ++i) x.tab();
        REQUIRE(focused() == &tile.removeButton());
        REQUIRE(tile.hasKeyboardRing());
    };
    const auto keptIt = [&]
    {
        CHECK(focused() == &tile.removeButton());
        CHECK(tile.hasKeyboardRing());
        CHECK(MacPeer::front == &peer);
        x.tab();
        CHECK(focused() != &tile.removeButton());
        CHECK_FALSE(focused() == &x.body().canvas.sourceTile()->editButton()); // goes on from there
    };
    SECTION("in front")
    {
        tabToRemove();
        x.window->bringToFront();
        keptIt();
    }
    SECTION("behind another app")
    {
        tabToRemove();
        MacPeer::leaveApp();
        REQUIRE(focused() == nullptr);
        SECTION("macOS activates MicChain before") { MacPeer::appActive = true; x.window->bringToFront(); }
        SECTION("macOS activates MicChain a little later") { x.window->bringToFront(); }
        MacPeer::activateApp();
        keptIt();
    }
    SECTION("behind a plugin's window")
    {
        tabToRemove();
        MacWindow plugin(false);
        plugin.toFront(true);
        REQUIRE(MacPeer::front != &peer);
        x.window->bringToFront();
        keptIt();
    }
    SECTION("no control had the focus")
    {
        x.window->bringToFront();
        CHECK(focused() == x.window.get());
        x.tab();
        CHECK(focused() == &x.body().canvas.sourceTile()->editButton());
    }
    SECTION("closed: starts at the top")
    {
        tabToRemove();
        MacPeer::leaveApp(); // JUCE remembers the control
        MacPeer::activateApp();
        x.window->hideWindow();
        CHECK_FALSE(x.window->isVisible());
        x.body().focusLater = &tile; // its plugin was loaded while the window was closed
        x.window->bringToFront();
        CHECK(focused() == x.window.get());
        MacPeer::activateApp(); // JUCE sets the focus once more
        CHECK(focused() == x.window.get());
        CHECK_FALSE(tile.hasKeyboardRing());
        CHECK(MacPeer::front == &peer);
        x.tab();
        CHECK(focused() == &x.body().canvas.sourceTile()->editButton());
    }
    SECTION("closed while a plugin's window has the focus: starts at the top")
    {
        tabToRemove();
        MacWindow plugin(false);
        x.window->hideWindow();
        x.window->bringToFront();
        CHECK(focused() == x.window.get());
        CHECK_FALSE(tile.hasKeyboardRing());
        x.tab();
        CHECK(focused() == &x.body().canvas.sourceTile()->editButton());
    }
}

TEST_CASE("main window: Open leaves the focus in an open dialog (#147)", "[ui][focus]")
{
    ContentRig f;
    f.c.insert(0, "gain");
    MacPeer::appActive = true;
    OffscreenWindow x(f, 720, true);
    x.tab();
    auto* const before = focused();
    const bool closed = GENERATE(false, true);
    const bool otherApp = GENERATE(false, true);
    CAPTURE(closed, otherApp);
    if (closed) x.window->hideWindow();
    auto dialog = std::make_unique<MacWindow>(true);
    if (otherApp) MacPeer::leaveApp();
    x.window->bringToFront();
    if (otherApp) MacPeer::activateApp();
    CHECK(focused() == &dialog->field);
    CHECK(MacPeer::front == dialog->getPeer());
    CHECK(x.window->isShowing());
    dialog.reset();
    x.window->bringToFront(); // or a click on it
    CHECK(focused() == (closed ? x.window.get() : before));
}

TEST_CASE("main window: Open leaves the focus in an open file chooser (#147)", "[ui][focus]")
{
    ContentRig f;
    MacPeer::appActive = true;
    OffscreenWindow x(f, 720, true);
    struct StandIn : juce::Component // JUCE's modal component for the macOS panel
    {
        juce::ComponentPeer* createNewPeer(int flags, void*) override { return new MacPeer(*this, flags); }
    } chooser;
    chooser.setAccessible(false);
    chooser.setVisible(true);
    chooser.addToDesktop(0);
    chooser.enterModalState(false);
    static_cast<MacPeer&>(x.peer()).resign();
    MacPeer::key = nullptr; // the panel has the focus
    x.window->bringToFront();
    CHECK(MacPeer::key == nullptr);
    CHECK(focused() == nullptr);
    chooser.exitModalState(0);
}

TEST_CASE("main window: Open gives the focus to a node that was added while another app was in front, once (#147)", "[ui][focus]")
{
    ContentRig f;
    MacPeer::appActive = true;
    f.r.registerNode("slow", "Slow", [] { MacPeer::leaveApp(); return std::make_unique<PlaceholderNode>("slow"); });
    OffscreenWindow x(f, 720, true);
    auto& w = x.body();
    w.select(NodeCanvas::addChainEntryId);
    auto* button = w.addPanel.itemButton("+ Slow");
    for (int i = 0; i < 40 && focused() != button; ++i) x.tab();
    REQUIRE(focused() == button);
    pressReturn(x.peer());
    auto* tile = w.canvas.nodeTile(0);
    REQUIRE(tile != nullptr);
    REQUIRE(focused() == nullptr);
    SECTION("macOS activates MicChain before") { MacPeer::appActive = true; x.window->bringToFront(); }
    SECTION("macOS activates MicChain a little later") { x.window->bringToFront(); }
    SECTION("the Dock icon, without Open") {}
    MacPeer::activateApp();
    CHECK(focused() == &tile->editButton());
    CHECK(tile->hasKeyboardRing());
    x.window->grabKeyboardFocus(); // only once
    CHECK(focused() == x.window.get());
}

TEST_CASE("main window: moving a node with Cmd+Down takes no focus from a dialog or a control the user moved to (#148)", "[ui][focus]")
{
    const int from = GENERATE(0, 1, 2, 3); // the moved tile, a setting, Mute, nothing
    const int where = GENERATE(0, 1, 2, 3); // nothing happens, a dialog, + Add Chain, another tile
    INFO("from " << from << ", to " << where);
    ContentRig f;
    for (int i = 0; i < 3; ++i) f.c.insert(i, "gain");
    juce::TextEditor editor;
    editor.setSize(100, 20);
    std::unique_ptr<KeyboardFocusHost> dialog;
    OffscreenWindow x(f);
    auto& w = x.body();
    auto* tile = w.canvas.nodeTile(0);
    w.select(tile->getEntryId());
    const auto tabTo = [&](const std::function<bool(juce::Component*)>& there)
    {
        for (int i = 0; i < 60 && !there(focused()); ++i) x.tab();
        REQUIRE(there(focused()));
    };
    const std::function<bool(juce::Component*)> starts[] { [&](auto* c) { return c == &tile->editButton(); },
                                                           [&](auto* c) { return c == w.inspector.control("invert"); },
                                                           [&](auto* c) { return c == &w.muteToggle; } };
    if (from < 3) tabTo(starts[from]);
    juce::Component* const targets[] { &tile->editButton(), &editor, &w.canvas.addButton, &w.canvas.nodeTile(2)->editButton() };
    auto* target = targets[where];
    const auto before = f.c.beforeChange;
    bool done = false;
    f.c.beforeChange = [&] // stands for a plugin that runs a message loop while it is re-created
    {
        if (std::exchange(done, true)) return;
        if (where == 1)
        {
            x.peer().focused = false;
            x.peer().handleFocusLoss();
            dialog = std::make_unique<KeyboardFocusHost>(editor);
            editor.grabKeyboardFocus();
        }
        else if (where > 1) tabTo([&](auto* c) { return c == target; });
        if (before) before();
    };
    x.peer().press(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier);
    f.c.beforeChange = before;
    REQUIRE(f.c.indexOf(tile->getEntryId()) == 1);
    INFO("focus: " << (focused() != nullptr ? nameOf(*focused()) : juce::String("none")));
    CHECK(focused() == target);
    CHECK(x.peer().focused == (where != 1));
    if (where == 0) CHECK(tile->hasKeyboardRing());
    if (where != 1) return;
    dialog.reset();
    x.peer().focused = true;
    x.peer().handleFocusGain();
    CHECK(focused() == &tile->editButton());
}

TEST_CASE("main window: Cmd+Down on a tile's Enable leads to its edit button if the plugin fails to load (#148)", "[ui][focus]")
{
    ContentRig f;
    bool loads = true;
    f.r.registerNode("flaky", "Flaky", [&]() -> std::unique_ptr<NodeBase>
    {
        if (loads) return std::make_unique<micchain::GainNode>();
        return std::make_unique<PlaceholderNode>("flaky");
    });
    f.c.insert(0, "flaky");
    f.c.insert(1, "gain");
    f.c.insert(2, "gain");
    OffscreenWindow x(f);
    auto& w = x.body();
    auto* tile = w.canvas.nodeTile(0);
    w.select(tile->getEntryId());
    const auto tabTo = [&](juce::Component& c)
    {
        for (int i = 0; i < 40 && focused() != &c; ++i) x.tab();
        REQUIRE(focused() == &c);
    };
    const auto moveDown = [&]
    {
        loads = false;
        x.peer().press(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier);
        REQUIRE(f.c.indexOf(tile->getEntryId()) == 1);
        REQUIRE(tile->isMissing());
    };
    SECTION("with a ring")
    {
        tabTo(tile->bypassButton());
        moveDown();
        CHECK(focused() == &tile->editButton());
        CHECK(tile->hasKeyboardRing());
    }
    SECTION("without a ring: none appears")
    {
        tile->bypassButton().grabKeyboardFocus();
        REQUIRE(focused() == &tile->bypassButton());
        REQUIRE_FALSE(tile->hasKeyboardRing());
        moveDown();
        CHECK(focused() != &tile->editButton());
        CHECK_FALSE(tile->hasKeyboardRing());
    }
    SECTION("already missing: the focus stays on Remove")
    {
        loads = false;
        f.c.move(f.c.entryId(2), 1); // re-creates the plugins
        REQUIRE(tile->isMissing());
        tabTo(tile->removeButton());
        moveDown();
        CHECK(focused() == &tile->removeButton());
        CHECK(tile->hasKeyboardRing());
    }
}

TEST_CASE("main window: Cmd+Down on a tile's Remove keeps the focus there (#148)", "[ui][focus]")
{
    ContentRig f;
    f.c.insert(0, "gain");
    f.c.insert(1, "gain");
    OffscreenWindow x(f);
    auto* tile = x.body().canvas.nodeTile(0);
    for (int i = 0; i < 40 && focused() != &tile->removeButton(); ++i) x.tab();
    REQUIRE(focused() == &tile->removeButton());
    x.peer().press(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier);
    CHECK(f.c.indexOf(tile->getEntryId()) == 1);
    CHECK(focused() == &tile->removeButton());
    CHECK(tile->hasKeyboardRing());
}
