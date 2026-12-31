#include "ui/MicChainLookAndFeel.h"

namespace micchain
{
using juce::Colour;
namespace
{
constexpr int valueBoxW = 65, valueBoxH = 20, valueBoxGap = 12, trackThickness = 8, thumbSize = 16;

juce::TextLayout tooltipLayout(const juce::String& text, Colour surface)
{
    juce::AttributedString s;
    s.setJustification(juce::Justification::centredLeft);
    s.append(text, theme::font(theme::fontBody), surface);
    juce::TextLayout tl;
    tl.createLayoutWithBalancedLineLengths(s, 400.f);
    return tl;
}
}

MicChainLookAndFeel::MicChainLookAndFeel() { applyPalette(theme::light()); }

void MicChainLookAndFeel::applyPalette(const theme::Palette& p)
{
    using namespace juce;
    theme::setCurrent(p);
    chevron = theme::icon(theme::Icon::chevron); checkOn = theme::icon(theme::Icon::checkboxOn); checkOff = theme::icon(theme::Icon::checkboxOff);
    surface = Colour(p.surface); ink = Colour(p.ink); hover = Colour(p.hover); pressed = Colour(p.pressed);
    sliderTrack = Colour(p.sliderTrack);
    setColourScheme({ surface, surface, surface, ink, ink, ink, ink, hover, ink });
    setColour(ResizableWindow::backgroundColourId, surface);
    setColour(Label::textColourId, ink);
    setColour(ComboBox::backgroundColourId, Colours::transparentBlack);
    setColour(ComboBox::textColourId, ink);
    setColour(ComboBox::outlineColourId, ink);
    setColour(ComboBox::arrowColourId, ink);
    setColour(PopupMenu::backgroundColourId, surface.withAlpha((juce::uint8) 254)); // not opaque -> transparent popup window -> round corners
    setColour(PopupMenu::textColourId, ink);
    setColour(PopupMenu::headerTextColourId, ink);
    setColour(PopupMenu::highlightedBackgroundColourId, hover);
    setColour(PopupMenu::highlightedTextColourId, ink);
    setColour(TextButton::buttonColourId, Colours::transparentBlack);
    setColour(TextButton::buttonOnColourId, pressed);
    setColour(TextButton::textColourOffId, ink);
    setColour(TextButton::textColourOnId, ink);
    setColour(ToggleButton::textColourId, ink);
    setColour(ToggleButton::tickColourId, ink);
    setColour(Slider::textBoxTextColourId, ink);
    setColour(Slider::textBoxOutlineColourId, ink);
    setColour(Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour(Slider::textBoxHighlightColourId, hover);
    setColour(TextEditor::backgroundColourId, surface);
    setColour(TextEditor::textColourId, ink);
    setColour(TextEditor::highlightColourId, Colour(theme::select).withAlpha(0.5f));
    setColour(TextEditor::highlightedTextColourId, ink);
    setColour(TextEditor::outlineColourId, ink);
    setColour(TextEditor::focusedOutlineColourId, ink);
    setColour(CaretComponent::caretColourId, ink);
    setColour(AlertWindow::backgroundColourId, surface);
    setColour(AlertWindow::textColourId, ink);
    setColour(AlertWindow::outlineColourId, ink);
    setColour(TooltipWindow::backgroundColourId, ink);
    setColour(TooltipWindow::textColourId, surface);
    setColour(TooltipWindow::outlineColourId, ink);
    setColour(ScrollBar::thumbColourId, ink.withAlpha(0.3f));
    setColour(ScrollBar::trackColourId, Colours::transparentBlack);
    setColour(ScrollBar::backgroundColourId, Colours::transparentBlack);
}

juce::Typeface::Ptr MicChainLookAndFeel::getTypefaceForFont(const juce::Font& f)
{
    if (f.getTypefaceName() == juce::Font::getDefaultSansSerifFontName()) return theme::typeface(f.isBold());
    return LookAndFeel_V4::getTypefaceForFont(f);
}

juce::MouseCursor MicChainLookAndFeel::getMouseCursorFor(juce::Component& c)
{
    const bool clickable = dynamic_cast<juce::Button*>(&c) || dynamic_cast<juce::ComboBox*>(&c) || dynamic_cast<juce::Slider*>(&c);
    if (!clickable) return LookAndFeel_V4::getMouseCursorFor(c);
    if (!c.isEnabled()) return juce::MouseCursor::NormalCursor; // also overrides an explicit hand (Scan while scanning)
    const auto own = c.getMouseCursor();
    return own == juce::MouseCursor::NormalCursor ? juce::MouseCursor::PointingHandCursor : own;
}

//==============================================================================
void MicChainLookAndFeel::drawComboBox(juce::Graphics& g, int width, int height, bool isButtonDown, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float>((float) width, (float) height).reduced(0.5f);
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(r, theme::radius);
    if (box.isEnabled() && (isButtonDown || box.isPopupActive() || box.isMouseOver(true)))
    {
        g.setColour(isButtonDown || box.isPopupActive() ? pressed : hover);
        g.fillRoundedRectangle(r, theme::radius);
    }
    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(r, theme::radius, 1.f);
    const float divX = (float) width - 19.5f; // 1 px divider, 2 px gap, 16 px chevron, 1 px border
    g.drawVerticalLine((int) divX, 1.f, (float) height - 1.f);
    // natural 16 px size: drawWithin would scale the glyph (its bounds are smaller than the 16 px viewBox) up to the box
    chevron->draw(g, 1.f, juce::AffineTransform::translation((float) width - 17.f, std::round(((float) height - 16.f) * 0.5f)));
}

juce::Font MicChainLookAndFeel::getComboBoxFont(juce::ComboBox&) { return theme::font(theme::fontBody); }

void MicChainLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    label.setBorderSize({});
    label.setBounds(4, 0, juce::jmax(0, box.getWidth() - 4 - 22), box.getHeight());
    label.setFont(getComboBoxFont(box));
}

juce::Font MicChainLookAndFeel::getPopupMenuFont() { return theme::font(theme::fontBody); }

void MicChainLookAndFeel::preparePopupMenuWindow(juce::Component& menu)
{
    static struct : juce::KeyListener
    {
        bool keyPressed(const juce::KeyPress& k, juce::Component*) override { return k.isKeyCode(juce::KeyPress::spaceKey) && theme::isKeyRepeat(); }
    } heldSpace;
    menu.addKeyListener(&heldSpace);
}

void MicChainLookAndFeel::drawPopupMenuBackground(juce::Graphics& g, int width, int height)
{
    const auto r = juce::Rectangle<float>((float) width, (float) height);
    g.setColour(surface);
    g.fillRoundedRectangle(r, theme::radius);
    g.setColour(ink);
    g.drawRoundedRectangle(r.reduced(0.5f), theme::radius, 1.f);
}

void MicChainLookAndFeel::drawPopupMenuItem(juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                            bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                                            const juce::String& shortcutKeyText, const juce::Drawable* icon, const juce::Colour* textColour)
{
    // V4 draws disabled items at 50% of the text colour; the design wants ink @40%
    const auto c = (textColour != nullptr ? *textColour : findColour(juce::PopupMenu::textColourId)).withMultipliedAlpha(isActive ? 1.f : 0.8f);
    LookAndFeel_V4::drawPopupMenuItem(g, area, isSeparator, isActive, isHighlighted, isTicked, hasSubMenu, text, shortcutKeyText, icon, &c);
}

//==============================================================================
void MicChainLookAndFeel::drawLinearSlider(juce::Graphics& g, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                                           float maxSliderPos, juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearHorizontal)
        return LookAndFeel_V4::drawLinearSlider(g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, s);
    const float alpha = s.isEnabled() ? 1.f : theme::disabledAlpha;
    // the thumb travels x..x+width; the round-capped track extends a thumb radius past both ends (see getSliderLayout)
    const float ext = (float) (thumbSize - trackThickness) * 0.5f;
    const float cy = (float) y + (float) height * 0.5f, x0 = (float) x - ext, x1 = (float) (x + width) + ext;
    const juce::PathStrokeType stroke((float) trackThickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    auto line = [&](float from, float to, Colour c)
    {
        juce::Path p;
        p.startNewSubPath(from, cy);
        p.lineTo(to, cy);
        g.setColour(c.withMultipliedAlpha(alpha));
        g.strokePath(p, stroke);
    };
    line(x0, x1, sliderTrack);
    line(x0, juce::jlimit(x0, x1, sliderPos), ink);
    g.setColour(Colour(theme::accent).withMultipliedAlpha(alpha));
    g.fillEllipse(juce::Rectangle<float>((float) thumbSize, (float) thumbSize).withCentre({ sliderPos, cy }));
}

juce::Slider::SliderLayout MicChainLookAndFeel::getSliderLayout(juce::Slider& s)
{
    if (s.getSliderStyle() != juce::Slider::LinearHorizontal || s.getTextBoxPosition() != juce::Slider::TextBoxRight)
        return LookAndFeel_V4::getSliderLayout(s);
    const auto b = s.getLocalBounds();
    juce::Slider::SliderLayout l;
    l.textBoxBounds = { b.getRight() - valueBoxW, b.getCentreY() - valueBoxH / 2, valueBoxW, valueBoxH };
    // Inset by the thumb radius so the thumb stays inside at min/max; the drawn track (with caps) spans the area left of the gap.
    l.sliderBounds = b.withRight(l.textBoxBounds.getX() - valueBoxGap).reduced(thumbSize / 2, 0);
    return l;
}

int MicChainLookAndFeel::getSliderThumbRadius(juce::Slider&) { return thumbSize / 2; }

juce::Label* MicChainLookAndFeel::createSliderTextBox(juce::Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox(s);
    l->setFont(theme::font(theme::fontLabel, true));
    l->setJustificationType(juce::Justification::centredRight);
    l->setBorderSize({ 0, 4, 0, 17 }); // design: values end 17 px inside the box
    l->setColour(juce::Label::textColourId, ink);
    l->setColour(juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    l->setColour(juce::Label::outlineColourId, ink);
    l->setColour(juce::Label::outlineWhenEditingColourId, ink);
    l->setColour(juce::TextEditor::backgroundColourId, surface);
    return l;
}

void MicChainLookAndFeel::drawLabel(juce::Graphics& g, juce::Label& label)
{
    // Same as LookAndFeel_V2::drawLabel, but the outline (if any) is a 1 px rounded rectangle.
    const float alpha = label.isEnabled() ? 1.f : theme::disabledAlpha;
    const auto r = label.getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(label.findColour(juce::Label::backgroundColourId));
    g.fillRoundedRectangle(r, theme::radius);
    if (!label.isBeingEdited())
    {
        const auto f = getLabelFont(label);
        const auto area = getLabelBorderSize(label).subtractedFrom(label.getLocalBounds());
        g.setColour(label.findColour(juce::Label::textColourId).withMultipliedAlpha(alpha));
        g.setFont(f);
        g.drawFittedText(label.getText(), area, label.getJustificationType(), juce::jmax(1, (int) ((float) area.getHeight() / f.getHeight())),
                         label.getMinimumHorizontalScale());
    }
    g.setColour(label.findColour(juce::Label::outlineColourId).withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(r, theme::radius, 1.f);
}

//==============================================================================
void MicChainLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down)
{
    const float alpha = b.isEnabled() ? 1.f : theme::disabledAlpha;
    const juce::Rectangle<float> box(0.f, std::floor(((float) b.getHeight() - 16.f) * 0.5f), 16.f, 16.f);
    if (b.isEnabled() && (highlighted || down))
    {
        g.setColour(down ? pressed : hover);
        g.fillRoundedRectangle(box.expanded(2.f), theme::radius);
    }
    (b.getToggleState() ? checkOn : checkOff)->drawWithin(g, box, juce::RectanglePlacement::centred, alpha);
    g.setColour(b.findColour(juce::ToggleButton::textColourId).withMultipliedAlpha(alpha));
    g.setFont(theme::font(theme::fontBody));
    g.drawText(b.getButtonText(), b.getLocalBounds().withTrimmedLeft(20), juce::Justification::centredLeft, true);
}

void MicChainLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& background, bool highlighted, bool down)
{
    const float alpha = b.isEnabled() ? 1.f : theme::disabledAlpha;
    const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(background.withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(r, theme::radius);
    if (b.isEnabled() && (highlighted || down))
    {
        g.setColour(down ? pressed : hover);
        g.fillRoundedRectangle(r, theme::radius);
    }
    g.setColour(ink.withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(r, theme::radius, 1.f);
}

juce::Font MicChainLookAndFeel::getTextButtonFont(juce::TextButton&, int) { return theme::font(theme::fontLabel, true); }

//==============================================================================
std::unique_ptr<juce::FocusOutline> MicChainLookAndFeel::createFocusOutlineForComponent(juce::Component&)
{
    struct Ring : juce::FocusOutline::OutlineWindowProperties
    {
        juce::Rectangle<int> getOutlineBounds(juce::Component& c) override { return c.getScreenBounds().expanded(theme::focusRingOutset); }
        void drawOutline(juce::Graphics& g, int width, int height) override
        {
            theme::drawFocusRing(g, juce::Rectangle<int>(width, height).toFloat());
        }
    };
    return std::make_unique<juce::FocusOutline>(std::make_unique<Ring>());
}

//==============================================================================
juce::AlertWindow* MicChainLookAndFeel::createAlertWindow(const juce::String& title, const juce::String& message, const juce::String& button1,
                                                          const juce::String& button2, const juce::String& button3, juce::MessageBoxIconType icon,
                                                          int numButtons, juce::Component* associated)
{
    auto* w = LookAndFeel_V4::createAlertWindow(title, message, button1, button2, button3, icon, numButtons, associated);
    for (int i = 0; i < w->getNumButtons(); ++i) theme::showKeyboardFocus(*w->getButton(i));
    return w;
}

int MicChainLookAndFeel::getAlertWindowButtonHeight() { return 23; } // like the Add Chain list items

juce::Font MicChainLookAndFeel::getAlertWindowTitleFont() { return theme::font(theme::fontCta, true); }
juce::Font MicChainLookAndFeel::getAlertWindowMessageFont() { return theme::font(theme::fontBody); }
juce::Font MicChainLookAndFeel::getAlertWindowFont() { return theme::font(theme::fontBody); }

//==============================================================================
void MicChainLookAndFeel::fillTextEditorBackground(juce::Graphics& g, int width, int height, juce::TextEditor& te)
{
    g.setColour(te.findColour(juce::TextEditor::backgroundColourId));
    g.fillRoundedRectangle(juce::Rectangle<float>((float) width, (float) height), theme::radius);
}

void MicChainLookAndFeel::drawTextEditorOutline(juce::Graphics& g, int width, int height, juce::TextEditor& te)
{
    const bool focused = te.isEnabled() && te.hasKeyboardFocus(true) && !te.isReadOnly();
    g.setColour(te.findColour(focused ? juce::TextEditor::focusedOutlineColourId : juce::TextEditor::outlineColourId)
                    .withMultipliedAlpha(te.isEnabled() ? 1.f : theme::disabledAlpha));
    g.drawRoundedRectangle(juce::Rectangle<float>((float) width, (float) height).reduced(0.5f), theme::radius, 1.f);
}

//==============================================================================
juce::Rectangle<int> MicChainLookAndFeel::getTooltipBounds(const juce::String& tip, juce::Point<int> pos, juce::Rectangle<int> parent)
{
    const auto tl = tooltipLayout(tip, surface);
    const int w = (int) (tl.getWidth() + 14.f), h = (int) (tl.getHeight() + 8.f);
    return juce::Rectangle<int>(pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 24,
                                pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h)
        .constrainedWithin(parent);
}

void MicChainLookAndFeel::drawTooltip(juce::Graphics& g, const juce::String& text, int width, int height)
{
    g.setColour(findColour(juce::TooltipWindow::backgroundColourId));
    g.fillRoundedRectangle(juce::Rectangle<float>((float) width, (float) height), theme::radius);
    tooltipLayout(text, surface).draw(g, juce::Rectangle<float>((float) width, (float) height).reduced(7.f, 4.f));
}
}
