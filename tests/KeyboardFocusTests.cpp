// The ring of a control that has the keyboard focus (#124) and Tab in the main window (#126), with real focus, Tab and clicks in an off-screen window.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include "ContentFixture.h"
#include "KeyboardFocusHost.h"
#include "PumpUntil.h"
#include "nodes/GainNode.h"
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

// Return only: juce::Button does not react to Space (#133).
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

TEST_CASE("keyboard focus: every button and dropdown of every screen has a ring that is not cut off (#124)", "[ui][focus]")
{
    FocusFix x;
    x.f.addPlugin("AUFilter", "Apple");
    juce::AudioPluginFormatManager formats;
    x.f.r.setFallback(makePluginFallback(x.f.known, formats));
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
    w.header.pollModel = [&] { w.setModel(m); return m; };
    w.header.refresh();

    std::set<juce::Component*> seen;
    const auto check = [&]
    {
        std::vector<juce::Component*> controls;
        collect(w, controls);
        for (auto* c : controls)
        {
            INFO(nameOf(*c));
            CHECK(c->hasFocusOutline());
            CHECK_FALSE(c->getMouseClickGrabsKeyboardFocus());
            CHECK(c->getParentComponent()->getLocalBounds().contains(c->getBounds().expanded(theme::focusRingOutset)));
            seen.insert(c);
        }
        return controls.size();
    };
    check();
    std::vector<ChainController::EntryId> screens { NodeCanvas::sourceEntryId, NodeCanvas::sinkEntryId };
    for (int i = 0; i < x.f.c.size(); ++i) screens.push_back(x.f.c.entryId(i));
    for (auto id : screens) { w.select(id); check(); }
    w.select(NodeCanvas::addChainEntryId);
    const auto collapsed = check();
    auto* group = w.addPanel.groupButton("Apple");
    REQUIRE(group != nullptr);
    group->onClick();
    CHECK(check() == collapsed + 1);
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
// The real main window as it is right after opening, off-screen: the window itself has the focus. Add chain entries and plugins first.
struct OffscreenWindow
{
    struct Window : MainWindow
    {
        using MainWindow::MainWindow;
        juce::ComponentPeer* createNewPeer(int flags, void*) override { return new OffscreenPeer(*this, flags); }
    };
    MicChainLookAndFeel look;
    ContentRig& f;
    std::unique_ptr<Window> window;

    explicit OffscreenWindow(ContentRig& rig, int height = 720) : f(rig)
    {
        juce::LookAndFeel::setDefaultLookAndFeel(&look);
        window = std::make_unique<Window>(f.c, f.r, f.store, f.known, f.scanner, f.dir.getChildFile("plugins.xml"), false);
        sealOff(window->body());
        window->removeFromDesktop(); // the base class constructor made a hidden native window
        window->setAccessible(false);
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
