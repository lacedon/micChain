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
    AccentButton scan("Scan Plugins"); // explicit hand, disabled while scanning
    scan.setEnabled(false);
    CHECK(lnf.getMouseCursorFor(scan) == juce::MouseCursor::NormalCursor);
    juce::TextButton drag; drag.setMouseCursor(juce::MouseCursor::DraggingHandCursor); // explicit cursors are kept
    CHECK(lnf.getMouseCursorFor(drag) == juce::MouseCursor::DraggingHandCursor);
}
