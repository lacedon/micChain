#include <catch2/catch_test_macros.hpp>
#include "ui/MicChainLookAndFeel.h"
#include "ui/AddChainPanel.h"
#include "ui/Inspector.h"
#include "ui/NodeCanvas.h"
using namespace micchain;

TEST_CASE("look and feel: default sans fonts resolve to bundled Inter, bold included")
{
    MicChainLookAndFeel lnf;
    CHECK(lnf.getTypefaceForFont(juce::Font(juce::FontOptions(12.f)))->getName() == "Inter");
    const auto bold = lnf.getTypefaceForFont(juce::Font(juce::FontOptions(12.f, juce::Font::bold)));
    CHECK(bold->getName() == "Inter");
    CHECK(bold->getStyle() == "Bold");
    CHECK(theme::font(12.f, true).getTypefacePtr() == theme::typeface(true));
}

TEST_CASE("theme: every icon parses from the bundled SVGs")
{
    for (auto i : { theme::Icon::checkboxOn, theme::Icon::checkboxOff, theme::Icon::dragHandle, theme::Icon::chevron,
                    theme::Icon::edit, theme::Icon::remove })
    {
        auto d = theme::icon(i);
        REQUIRE(d != nullptr);
        CHECK(!d->getDrawableBounds().isEmpty());
    }
}

TEST_CASE("look and feel: slider value box is 65x20 at the right with a 12 px gap")
{
    MicChainLookAndFeel lnf;
    juce::Slider s(juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight);
    s.setBounds(0, 0, 300, 20);
    const auto l = lnf.getSliderLayout(s);
    CHECK(l.textBoxBounds == juce::Rectangle<int>(235, 0, 65, 20));
    CHECK(l.sliderBounds.getRight() + 8 + 12 == 235); // thumb radius + gap
    CHECK(l.sliderBounds.getX() == 8);
}

TEST_CASE("look and feel: alert buttons are 23 px tall (like the Add Chain items); popup menus are non-opaque for round corners")
{
    MicChainLookAndFeel lnf;
    juce::AlertWindow w("t", "m", juce::MessageBoxIconType::NoIcon);
    w.setLookAndFeel(&lnf);
    w.addButton("Save", 1);
    juce::Button* b = nullptr;
    for (auto* c : w.getChildren()) if (auto* x = dynamic_cast<juce::Button*>(c)) b = x;
    REQUIRE(b != nullptr);
    CHECK(b->getHeight() == 23);
    CHECK_FALSE(lnf.findColour(juce::PopupMenu::backgroundColourId).isOpaque());
    w.setLookAndFeel(nullptr);
}

TEST_CASE("look and feel: every help tooltip keeps its explicit lines (paths and N ms never wrap)")
{
    micchain::MicChainLookAndFeel lnf;
    micchain::Inspector ins;
    const juce::String tips[] = { micchain::AddChainPanel::pluginsHelpText(), micchain::NodeCanvas::latencyHelpText(),
                                  ins.channelHelp().getTooltip(), ins.bufferHelp().getTooltip(), ins.monitorHelp().getTooltip(),
                                  ins.blackHoleHelp().getTooltip() };
    const int lineH = lnf.getTooltipBounds("X", {}, { 0, 0, 2000, 2000 }).getHeight() - 8;
    for (auto& t : tips)
    {
        const int lines = juce::StringArray::fromLines(t).size();
        CAPTURE(t);
        CHECK(std::abs(lnf.getTooltipBounds(t, {}, { 0, 0, 2000, 2000 }).getHeight() - 8 - lines * lineH) <= lines);
    }
}

TEST_CASE("look and feel: enabled buttons, dropdowns and sliders get the pointing hand; disabled and other components don't")
{
    MicChainLookAndFeel lnf;
    juce::ToggleButton toggle; juce::ComboBox box; juce::Slider slider; juce::Component plain;
    for (juce::Component* c : { (juce::Component*) &toggle, (juce::Component*) &box, (juce::Component*) &slider })
    {
        CHECK(lnf.getMouseCursorFor(*c) == juce::MouseCursor::PointingHandCursor);
        c->setEnabled(false);
        CHECK(lnf.getMouseCursorFor(*c) == juce::MouseCursor::NormalCursor);
    }
    CHECK(lnf.getMouseCursorFor(plain) == juce::MouseCursor::NormalCursor);
    AccentButton scan("Scan Plugins"); // explicit hand, except while scanning
    CHECK(lnf.getMouseCursorFor(scan) == juce::MouseCursor::PointingHandCursor);
    scan.setBusy(true);
    CHECK(lnf.getMouseCursorFor(scan) == juce::MouseCursor::ParentCursor); // shown as an arrow
    juce::TextButton drag; drag.setMouseCursor(juce::MouseCursor::DraggingHandCursor); // explicit cursors are kept
    CHECK(lnf.getMouseCursorFor(drag) == juce::MouseCursor::DraggingHandCursor);
}

namespace
{
// applyPalette also switches theme::current(); put light back so other tests see the default.
struct RestoreLight { ~RestoreLight() { theme::setCurrent(theme::light()); } };
bool sameRgb(juce::Colour c, juce::uint32 argb, int tol = 0)
{
    const juce::Colour e(argb);
    return std::abs(c.getRed() - e.getRed()) <= tol && std::abs(c.getGreen() - e.getGreen()) <= tol && std::abs(c.getBlue() - e.getBlue()) <= tol;
}
}

TEST_CASE("theme: current() starts as the light palette and setCurrent switches it")
{
    RestoreLight r;
    CHECK(&theme::current() == &theme::light());
    theme::setCurrent(theme::dark());
    CHECK(&theme::current() == &theme::dark());
}

TEST_CASE("look and feel: applyPalette(dark) re-colours the widgets with the swapped surface and ink; light restores them")
{
    RestoreLight r;
    MicChainLookAndFeel lnf;
    const auto& d = theme::dark();
    lnf.applyPalette(d);
    CHECK(&theme::current() == &d);
    using namespace juce;
    CHECK(sameRgb(lnf.findColour(ResizableWindow::backgroundColourId), d.surface));
    CHECK(sameRgb(lnf.findColour(Label::textColourId), d.ink));
    CHECK(sameRgb(lnf.findColour(ComboBox::textColourId), d.ink));
    CHECK(sameRgb(lnf.findColour(ComboBox::outlineColourId), d.ink));
    CHECK(sameRgb(lnf.findColour(ComboBox::arrowColourId), d.ink));
    CHECK(sameRgb(lnf.findColour(PopupMenu::backgroundColourId), d.surface));
    CHECK_FALSE(lnf.findColour(PopupMenu::backgroundColourId).isOpaque()); // still translucent for the round corners
    CHECK(sameRgb(lnf.findColour(PopupMenu::textColourId), d.ink));
    CHECK(lnf.findColour(PopupMenu::highlightedBackgroundColourId) == Colour(d.hover));
    CHECK(sameRgb(lnf.findColour(TextButton::textColourOffId), d.ink));
    CHECK(lnf.findColour(TextButton::buttonOnColourId) == Colour(d.pressed));
    CHECK(sameRgb(lnf.findColour(ToggleButton::textColourId), d.ink));
    CHECK(sameRgb(lnf.findColour(TextEditor::backgroundColourId), d.surface));
    CHECK(sameRgb(lnf.findColour(TextEditor::textColourId), d.ink));
    CHECK(sameRgb(lnf.findColour(AlertWindow::backgroundColourId), d.surface));
    CHECK(sameRgb(lnf.findColour(AlertWindow::textColourId), d.ink));
    CHECK(sameRgb(lnf.findColour(TooltipWindow::backgroundColourId), d.ink));
    CHECK(sameRgb(lnf.findColour(TooltipWindow::textColourId), d.surface));
    CHECK(sameRgb(lnf.findColour(ScrollBar::thumbColourId), d.ink));
    CHECK(sameRgb(lnf.findColour(Slider::textBoxOutlineColourId), d.ink));
    // not themed: the yellow selection highlight
    CHECK(sameRgb(lnf.findColour(TextEditor::highlightColourId), theme::select));

    lnf.applyPalette(theme::light());
    CHECK(&theme::current() == &theme::light());
    CHECK(sameRgb(lnf.findColour(ResizableWindow::backgroundColourId), theme::surface));
    CHECK(sameRgb(lnf.findColour(Label::textColourId), theme::ink));
    CHECK(sameRgb(lnf.findColour(TooltipWindow::backgroundColourId), theme::ink));
}

TEST_CASE("look and feel: a freshly built one is the light theme")
{
    RestoreLight r;
    MicChainLookAndFeel lnf;
    CHECK(sameRgb(lnf.findColour(juce::ResizableWindow::backgroundColourId), theme::surface));
}

TEST_CASE("look and feel: drawing follows the applied palette (popup menu background pixel)")
{
    RestoreLight r;
    MicChainLookAndFeel lnf;
    auto centre = [&](const theme::Palette& p)
    {
        lnf.applyPalette(p);
        juce::Image img(juce::Image::ARGB, 60, 60, true);
        juce::Graphics g(img);
        lnf.drawPopupMenuBackground(g, 60, 60);
        return img.getPixelAt(30, 30);
    };
    CHECK(sameRgb(centre(theme::dark()), theme::dark().surface, 1));
    CHECK(sameRgb(centre(theme::light()), theme::light().surface, 1));
}

TEST_CASE("look and feel: an alert with zero-width characters in a name is laid out (hung before JUCE 8.0.11)")
{
    MicChainLookAndFeel lnf;
    juce::LookAndFeel::setDefaultLookAndFeel(&lnf);
    const juce::ScopeGuard restore { [] { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); } };
    // Hebrew and Arabic with vowel marks, Persian with ZWNJ, Burmese, zero-width space, a letter with a combining accent
    for (auto* name : { "\u05e9\u05b8\u05c1\u05dc\u05d5\u05b9\u05dd", "\u0642\u0650\u0631\u064e\u0627\u0621\u064e\u0629\u064c",
                        "\u0645\u06cc\u200c\u062e\u0648\u0627\u0647\u0645", "\u1021\u101e\u1036", "a\u200bb", "x\u0301" })
    {
        const auto text = "The preset \"" + juce::String::fromUTF8(name) + "\" has nodes that this version of MicChain does not know, "
                          "so they were left out: \"x\".\n\nThe preset itself still has them. If you save over it, they are lost.";
        const juce::AlertWindow w("MicChain", text, juce::MessageBoxIconType::WarningIcon); // laid out here, never shown
        CHECK(w.getHeight() > 100);
    }
}
