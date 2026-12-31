#pragma once
#include "ui/Theme.h"

// Default LookAndFeel for the redesign (set in Main.cpp). Styles stock JUCE widgets per REDESIGN_PLAN §4 / §6:
//   - every default sans-serif font resolves to bundled Inter (bold if the font is bold)
//   - ComboBox: dropdown row (1 px ink border, radius 4, divider + chevron, 12 Regular text, 4 px left pad),
//     hover = theme::hover, pressed/popup open = theme::pressed. Disabled: call setAlpha (theme::disabledAlpha) on it.
//   - Slider (LinearHorizontal + TextBoxRight): 8 px round-capped track (ink fill / sliderTrack rest), 16 px accent
//     thumb, value box forced to 65x20 at the right with a 12 px gap (1 px ink border, radius 4, 12 Bold, right-aligned).
//     Use slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 65, 20).
//   - ToggleButton: 16 px checkbox icon + 12 Regular label 4 px right of it; hover/pressed bg behind the icon.
//   - TextButton: outlined (1 px ink, radius 4), 12 Bold ink text; hover/pressed fills. Used by AlertWindow buttons (23 px tall).
//   - PopupMenu (radius 4, disabled items ink @40%), AlertWindow, Tooltip, ScrollBar, TextEditor colours/fonts per §6.
namespace micchain
{
class MicChainLookAndFeel : public juce::LookAndFeel_V4
{
public:
    MicChainLookAndFeel(); // light theme

    // Re-colours every widget with the palette and makes it theme::current(). Components that are already showing must be told
    // (Component::sendLookAndFeelChange on the top-level components) to repaint.
    void applyPalette(const theme::Palette&);

    juce::Typeface::Ptr getTypefaceForFont(const juce::Font&) override;
    // Enabled Button / ComboBox / Slider with no cursor of their own -> PointingHandCursor; disabled ones -> NormalCursor.
    juce::MouseCursor getMouseCursorFor(juce::Component&) override;

    void drawComboBox(juce::Graphics&, int width, int height, bool isButtonDown, int buttonX, int buttonY, int buttonW, int buttonH,
                      juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    juce::Font getPopupMenuFont() override;
    void preparePopupMenuWindow(juce::Component&) override; // a held Space opens a menu but does not choose in it
    void drawPopupMenuBackground(juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem(juce::Graphics&, const juce::Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                           bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText, const juce::Drawable* icon,
                           const juce::Colour* textColour) override;

    void drawLinearSlider(juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minSliderPos, float maxSliderPos,
                          juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Slider::SliderLayout getSliderLayout(juce::Slider&) override;
    int getSliderThumbRadius(juce::Slider&) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;
    void drawLabel(juce::Graphics&, juce::Label&) override;

    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour& background, bool highlighted, bool down) override;
    juce::Font getTextButtonFont(juce::TextButton&, int buttonHeight) override;

    // The keyboard focus ring around a control. Switched on per control with theme::showKeyboardFocus.
    std::unique_ptr<juce::FocusOutline> createFocusOutlineForComponent(juce::Component&) override;

    juce::AlertWindow* createAlertWindow(const juce::String& title, const juce::String& message, const juce::String& button1,
                                         const juce::String& button2, const juce::String& button3, juce::MessageBoxIconType,
                                         int numButtons, juce::Component* associated) override;
    int getAlertWindowButtonHeight() override;
    juce::Font getAlertWindowTitleFont() override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowFont() override;

    void fillTextEditorBackground(juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline(juce::Graphics&, int width, int height, juce::TextEditor&) override;

    juce::Rectangle<int> getTooltipBounds(const juce::String& tip, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
    void drawTooltip(juce::Graphics&, const juce::String& text, int width, int height) override;

private:
    juce::Colour surface, ink, hover, pressed, sliderTrack;
    std::unique_ptr<juce::Drawable> chevron = theme::icon(theme::Icon::chevron),
                                    checkOn = theme::icon(theme::Icon::checkboxOn),
                                    checkOff = theme::icon(theme::Icon::checkboxOff);
};
}
