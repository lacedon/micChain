// Issue #7: the dark theme as seen in the real components (pixels), not just in the palette tables.
#include <catch2/catch_test_macros.hpp>
#include "ContentFixture.h"
#include "KeyboardFocusHost.h"
#include "ui/MicChainLookAndFeel.h"
using namespace micchain;
using namespace micchain::test;

namespace
{
bool near(juce::Colour c, juce::uint32 argb, int tol = 2)
{
    const juce::Colour e(argb);
    return std::abs(c.getRed() - e.getRed()) <= tol && std::abs(c.getGreen() - e.getGreen()) <= tol && std::abs(c.getBlue() - e.getBlue()) <= tol;
}

int differentPixels(const juce::Image& a, const juce::Image& b)
{
    if (a.getBounds() != b.getBounds()) return -1;
    int n = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x) n += a.getPixelAt(x, y) != b.getPixelAt(x, y);
    return n;
}

// A window-less main content with the MicChain look and feel as the default, switchable between the two palettes.
struct Scene
{
    std::unique_ptr<MicChainLookAndFeel> lnf = std::make_unique<MicChainLookAndFeel>();
    ContentRig f;
    Scene() { juce::LookAndFeel::setDefaultLookAndFeel(lnf.get()); }
    ~Scene()
    {
        f.content.reset();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
        theme::setCurrent(theme::light());
    }
    MainWindow::Content& build() { return f.build(); }
    void use(const theme::Palette& p)
    {
        lnf->applyPalette(p);
        if (f.content != nullptr) f.content->sendLookAndFeelChange();
    }
    juce::Colour px(juce::Component& c, juce::Point<int> p) { return c.createComponentSnapshot(c.getLocalBounds(), false).getPixelAt(p.x, p.y); }
};
}

TEST_CASE("themed icons: dark icons are drawn in the light ink, light icons in the dark ink")
{
    Scene s;
    for (auto* p : { &theme::dark(), &theme::light() })
    {
        theme::setCurrent(*p);
        for (auto i : { theme::Icon::checkboxOff, theme::Icon::dragHandle, theme::Icon::edit, theme::Icon::remove, theme::Icon::chevron, theme::Icon::question })
        {
            auto d = theme::icon(i);
            REQUIRE(d != nullptr);
            juce::Image img(juce::Image::ARGB, 64, 64, true);
            juce::Graphics g(img);
            d->drawWithin(g, img.getBounds().toFloat(), juce::RectanglePlacement::centred, 1.f);
            int solid = 0, wrong = 0;
            for (int y = 0; y < 64; ++y)
                for (int x = 0; x < 64; ++x)
                    if (const auto c = img.getPixelAt(x, y); c.getAlpha() >= 100) { ++solid; wrong += !near(c, p->ink, 6); } // the handle dots are 50% opaque
            INFO("icon " << (int) i << (p == &theme::dark() ? " dark" : " light"));
            CHECK(solid > 0);
            CHECK(wrong == 0);
        }
    }
}

TEST_CASE("themed UI: the body and the sidebar swap with the palette")
{
    Scene s;
    auto& c = s.build();
    const juce::Point<int> body { 600, 150 }, sidebar { 160, 300 };
    CHECK(near(s.px(c, body), theme::light().surface));
    CHECK(near(s.px(c, sidebar), theme::light().sidebar));
    s.use(theme::dark());
    CHECK(near(s.px(c, body), theme::dark().surface));
    CHECK(near(s.px(c, sidebar), theme::dark().sidebar));
    s.use(theme::light());
    CHECK(near(s.px(c, body), theme::light().surface));
}

TEST_CASE("themed UI: a node tile is the surface colour, so dark tiles are dark green")
{
    Scene s;
    s.f.c.insert(0, "gain");
    auto& c = s.build();
    auto* tile = c.canvas.nodeTile(0);
    REQUIRE(tile != nullptr);
    const auto p = c.getLocalPoint(tile, juce::Point<int> { 210, 30 }); // right of the meters, left of the buttons
    CHECK(near(s.px(c, p), theme::light().surface));
    s.use(theme::dark());
    CHECK(near(s.px(c, p), theme::dark().surface));
}

TEST_CASE("themed UI: the Add Chain button keeps its orange and its dark label in both themes")
{
    Scene s;
    auto& c = s.build();
    for (auto* p : { &theme::light(), &theme::dark() })
    {
        s.use(*p);
        auto& b = c.canvas.addButton;
        const auto snap = c.createComponentSnapshot(c.getLocalArea(&b, b.getLocalBounds()), false);
        CHECK(near(snap.getPixelAt(4, 4), theme::accent));
        int label = 0;
        for (int y = 0; y < snap.getHeight(); ++y)
            for (int x = 0; x < snap.getWidth(); ++x) label += near(snap.getPixelAt(x, y), theme::onAccent, 8);
        INFO((p == &theme::dark() ? "dark" : "light"));
        CHECK(label > 20); // the label is drawn in the dark green, not in the theme's ink
    }
}

TEST_CASE("themed UI: footer values use the current ink unless given a colour")
{
    Scene s;
    KeyValueView v("CPU:", true);
    CHECK(v.valueColour() == juce::Colour(theme::light().ink));
    theme::setCurrent(theme::dark());
    CHECK(v.valueColour() == juce::Colour(theme::dark().ink)); // follows the theme without being set again
    v.set("1%", juce::Colour(theme::danger));
    CHECK(v.valueColour() == juce::Colour(theme::danger));
    v.set("2%");
    CHECK(v.valueColour() == juce::Colour(theme::dark().ink));
}

TEST_CASE("themed UI: the meter track is drawn in the current ink")
{
    Scene s;
    for (auto* p : { &theme::light(), &theme::dark() })
    {
        theme::setCurrent(*p);
        juce::Image img(juce::Image::ARGB, 40, 8, true);
        juce::Graphics g(img);
        theme::drawMeterBar(g, img.getBounds().toFloat(), 0.f, juce::Colour(theme::meterIn));
        CHECK(near(img.getPixelAt(20, 4), p->ink));
    }
}

TEST_CASE("themed UI: the Inspector's labels are drawn in the current ink after a theme switch (not in the colour they were built with)")
{
    Scene s;
    auto& c = s.build();
    c.select(NodeCanvas::sourceEntryId); // "Microphone" / "Listening Mode" rows
    const juce::Rectangle<int> label { 332, 64, 70, 18 };
    for (auto* p : { &theme::light(), &theme::dark(), &theme::light() })
    {
        s.use(*p);
        const auto snap = c.createComponentSnapshot(label, false);
        int ink = 0;
        for (int y = 0; y < snap.getHeight(); ++y)
            for (int x = 0; x < snap.getWidth(); ++x) ink += near(snap.getPixelAt(x, y), p->ink, 6);
        INFO((p == &theme::dark() ? "dark" : "light"));
        CHECK(ink > 15);
    }
}

TEST_CASE("themed UI: the Output screen opened after a theme change looks like one built in the new theme (#132)", "[ui]")
{
    HeaderBar::Model m;
    m.devices = { { "u1", "Maono Fairy", 1, 0 }, { "bh", "BlackHole 2ch", 2, 2 }, { "hp", "Headphones", 0, 2 } };
    m.micUid = "u1"; m.sinkUid = "bh"; m.monitorUid = "hp"; m.monitorGainDb = -12.f; m.bufferSize = 128; // a Testing output: its level is shown
    for (const bool toDark : { true, false })
        for (const bool blackHole : { true, false })
            for (const bool open : { false, true }) // during the change
            {
                CAPTURE(toDark, blackHole, open);
                m.blackHoleInstalled = blackHole;
                const auto& before = toDark ? theme::light() : theme::dark();
                const auto& after = toDark ? theme::dark() : theme::light();
                Scene s;
                int fired = 0;
                auto showOutput = [&]() -> MainWindow::Content&
                {
                    auto& c = s.build();
                    c.header.onSinkChanged = c.header.onMonitorChanged = [&](juce::String) { ++fired; };
                    c.header.onSinkChannelChanged = c.header.onBufferSizeChanged = [&](int) { ++fired; };
                    c.header.onMonitorGainChanged = [&](float) { ++fired; };
                    c.header.setModel(m);
                    c.setModel(m);
                    c.select(NodeCanvas::sinkEntryId);
                    return c;
                };
                auto shot = [](juce::Component& c) { return c.createComponentSnapshot(c.getLocalBounds(), false, 1.f); };

                s.use(before);
                auto& c = showOutput();
                const auto old = shot(c.inspector);
                if (!open) c.select(NodeCanvas::sourceEntryId); // takes the Output controls out of the window
                s.use(after);
                if (!open) c.select(NodeCanvas::sinkEntryId);
                CHECK(c.inspector.monitorLevel().getValue() == -12.0);
                CHECK(c.inspector.monitorBox().getText() == "Headphones");
                CHECK(c.inspector.bufferBox().getText() == "128");
                const auto changed = shot(c.inspector);
                const auto fresh = shot(showOutput().inspector);
                CHECK(differentPixels(old, fresh) > 0);
                CHECK(differentPixels(changed, fresh) == 0);
                CHECK(fired == 0);
            }
}

TEST_CASE("themed UI: a text dialog open during a theme change looks like one built in the new theme (#139)", "[ui]")
{
    // made, never shown; without the edge: the rounded corners are not painted, so their pixels are random
    auto shot = [](juce::AlertWindow& w) { return w.createComponentSnapshot(w.getLocalBounds().reduced(8), false, 1.f); };
    for (const bool toDark : { true, false })
        for (const juce::String text : { "Voice", "" })
        {
            CAPTURE(toDark, text);
            const auto& before = toDark ? theme::light() : theme::dark();
            const auto& after = toDark ? theme::dark() : theme::light();
            Scene s;
            auto make = [&] { return MainWindow::Content::makeTextDialog("Save preset", "Preset name:", text, "Save"); };
            s.use(before);
            const auto dialog = make();
            auto& field = *dialog->getTextEditor("text");
            const auto old = shot(*dialog);
            const auto selection = text.isEmpty() ? juce::Range<int>() : juce::Range<int>(1, 3);
            field.setHighlightedRegion(selection);
            s.use(after);
            dialog->sendLookAndFeelChange();
            CHECK(field.getText() == text);
            CHECK(field.getHighlightedRegion() == selection);
            field.setHighlightedRegion({});
            const auto changed = shot(*dialog);
            const auto fresh = shot(*make());
            CHECK(differentPixels(old, fresh) > 0);
            CHECK(differentPixels(changed, fresh) == 0);
        }
}

TEST_CASE("themed UI: a theme change keeps the typed text, selection, cursor and focus of a text dialog (#139)", "[ui][focus]")
{
    for (const bool toDark : { true, false })
    {
        CAPTURE(toDark);
        Scene s;
        s.use(toDark ? theme::light() : theme::dark());
        const auto dialog = MainWindow::Content::makeTextDialog("Save preset", "Preset name:", "Voice", "Save");
        juce::Component parent; // first a child, then visible: never a window on the screen
        parent.setSize(dialog->getWidth(), dialog->getHeight());
        parent.addChildComponent(*dialog);
        dialog->setTopLeftPosition(0, 0);
        dialog->setVisible(true);
        KeyboardFocusHost host(parent);
        KeyboardFocusHost::settle(); // the field reports its first text asynchronously
        auto& field = *dialog->getTextEditor("text");
        auto type = [&](char c) { return host.peer().press(juce::KeyPress(c, {}, (juce::juce_wchar) c)); };
        field.grabKeyboardFocus();
        field.moveCaretToEnd();
        REQUIRE(type('s'));
        field.setCaretPosition(2);

        s.use(toDark ? theme::dark() : theme::light());
        host.sendLookAndFeelChange();
        CHECK(field.hasKeyboardFocus(false));
        CHECK(field.getText() == "Voices");
        CHECK(field.getCaretPosition() == 2);
        REQUIRE(type('x')); // goes to the cursor
        CHECK(field.getText() == "Voxices");

        field.moveCaretToEndOfLine(false); // starts a new undo step
        field.setHighlightedRegion({ 1, 4 });
        s.use(toDark ? theme::light() : theme::dark());
        host.sendLookAndFeelChange();
        CHECK(field.hasKeyboardFocus(false));
        CHECK(field.getHighlightedRegion() == juce::Range<int>(1, 4));
        REQUIRE(type('y')); // replaces the selection
        CHECK(field.getText() == "Vyces");

        // The undo history stores the old colours. Checked by giving the text the current colour: it has it already.
        s.use(toDark ? theme::dark() : theme::light());
        host.sendLookAndFeelChange();
        auto undoOrRedo = [&](juce::ModifierKeys mods, const juce::String& expected)
        {
            CAPTURE(expected);
            REQUIRE(host.peer().press('z', mods));
            CHECK(field.getText() == expected);
            const auto selection = field.getHighlightedRegion();
            const auto cursor = field.getCaretPosition();
            KeyboardFocusHost::settle(); // the field reports a change asynchronously
            CHECK(field.getText() == expected);
            CHECK(field.getHighlightedRegion() == selection);
            CHECK(field.getCaretPosition() == cursor);
            field.setHighlightedRegion({});
            const auto shown = field.createComponentSnapshot(field.getLocalBounds(), false, 1.f);
            field.applyColourToAllText(field.findColour(juce::TextEditor::textColourId), false);
            CHECK(differentPixels(shown, field.createComponentSnapshot(field.getLocalBounds(), false, 1.f)) == 0);
        };
        const juce::ModifierKeys command(juce::ModifierKeys::commandModifier);
        undoOrRedo(command, "Voxices");
        undoOrRedo(command.withFlags(juce::ModifierKeys::shiftModifier), "Vyces");
        parent.removeChildComponent(dialog.get());
        KeyboardFocusHost::settle();
    }
}

// Hidden: renders the main window in both themes for a visual check against the issue screenshot.
// PNGs go to $MICCHAIN_SHOTS_DIR (default /tmp/micchain-shots).
TEST_CASE("themed UI: snapshot of both themes", "[.snapshot]")
{
    Scene s;
    s.f.c.insert(0, "gain");
    s.f.c.insert(0, "gate");
    auto& c = s.build();
    c.select(NodeCanvas::sourceEntryId);
    juce::File dir(juce::SystemStats::getEnvironmentVariable("MICCHAIN_SHOTS_DIR", "/tmp/micchain-shots"));
    dir.createDirectory();
    for (auto [name, p] : { std::pair<const char*, const theme::Palette*> { "theme-light", &theme::light() }, { "theme-dark", &theme::dark() } })
    {
        s.use(*p);
        const auto img = c.createComponentSnapshot(c.getLocalBounds(), true, 1.f);
        auto f = dir.getChildFile(juce::String(name) + ".png");
        f.deleteFile();
        juce::FileOutputStream out(f);
        REQUIRE(out.openedOk());
        juce::PNGImageFormat().writeImageToStream(img, out);
    }
}
