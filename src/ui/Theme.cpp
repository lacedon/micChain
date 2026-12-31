#include "ui/Theme.h"
#include "MicChainAssets.h"
#include "platform/Keyboard.h"

namespace micchain::theme
{
const Palette& light()
{
    static constexpr Palette p { surface, ink, sidebar, watermark, sliderTrack, hover, pressed };
    return p;
}

const Palette& dark()
{
    // surface and ink swapped; sidebar = new ink @25% over new surface; the alpha tints follow the new ink.
    static constexpr Palette p { ink, surface, 0xff495549, 0x40b6bfc1, 0x80b6bfc1, 0x1ab6bfc1, 0x33b6bfc1 };
    return p;
}

namespace { const Palette* currentPalette = &light(); }
const Palette& current() { return *currentPalette; }
void setCurrent(const Palette& p) { currentPalette = &p; }

const Palette& resolve(ThemeMode m, bool osIsDark)
{
    return m == ThemeMode::dark || (m == ThemeMode::automatic && osIsDark) ? dark() : light();
}

juce::Typeface::Ptr typeface(bool bold)
{
    // Function-local statics: created on first use (after JUCE is initialised), shared by the LookAndFeel and theme::font.
    static const auto regular = juce::Typeface::createSystemTypefaceFor(MicChainAssets::InterRegular_ttf, (size_t) MicChainAssets::InterRegular_ttfSize);
    static const auto boldFace = juce::Typeface::createSystemTypefaceFor(MicChainAssets::InterBold_ttf, (size_t) MicChainAssets::InterBold_ttfSize);
    return bold ? boldFace : regular;
}

juce::Font font(float size, bool bold)
{
    return juce::Font(juce::FontOptions(typeface(bold)).withPointHeight(size)); // point height = Figma px font size
}

void drawShadow(juce::Graphics& g, juce::Rectangle<float> r, const juce::DropShadow& s, float cornerRadius)
{
    juce::Path p;
    p.addRoundedRectangle(r, cornerRadius);
    s.drawForPath(g, p);
}

float keyValueWidth(const juce::String& key, const juce::String& value, float size)
{
    return juce::GlyphArrangement::getStringWidth(font(size, true), key + " ")
         + juce::GlyphArrangement::getStringWidth(font(size), value);
}

void drawKeyValue(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& key, const juce::String& value,
                  std::optional<juce::Colour> valueColour, bool alignRight, float size)
{
    const auto bold = font(size, true);
    // Right-aligned ("CPU: 2.8%"): Figma's value glyphs are ~2 px narrower, so its key sits further right; split the difference
    // (key 1 px right, gap 1 px tighter) so the key lands within 1 px without the pair looking cramped.
    const float keyW = juce::GlyphArrangement::getStringWidth(bold, key + " ") - (alignRight ? 1.f : 0.f);
    if (alignRight) area = area.withLeft(juce::jmax(area.getX(), area.getRight() - keyValueWidth(key, value, size) + 1.f));
    const juce::Colour ink(current().ink);
    g.setColour(ink);
    g.setFont(bold);
    g.drawText(key, area.withWidth(juce::jmin(keyW, area.getWidth())), juce::Justification::centredLeft, true);
    g.setColour(valueColour.value_or(ink));
    g.setFont(font(size));
    g.drawText(value, area.withTrimmedLeft(keyW), juce::Justification::centredLeft, true);
}

void drawMeterBar(juce::Graphics& g, juce::Rectangle<float> area, float level01, juce::Colour fill)
{
    const float r = area.getHeight() * 0.5f;
    g.setColour(juce::Colour(current().ink));
    g.fillRoundedRectangle(area, r);
    const float w = area.getWidth() * juce::jlimit(0.f, 1.f, level01);
    if (w <= 0.f) return;
    g.setColour(fill);
    g.fillRoundedRectangle(area.withWidth(juce::jmax(area.getHeight(), w)), r); // round caps need >= one bar height
}

void drawSelection(juce::Graphics& g, juce::Rectangle<float> r, float cornerRadius, juce::Colour colour)
{
    g.setColour(colour);
    g.drawRoundedRectangle(r.reduced(1.f), juce::jmax(0.f, cornerRadius - 1.f), 2.f);
}

void drawFocusRing(juce::Graphics& g, juce::Rectangle<float> r)
{
    drawSelection(g, r, radius, juce::Colour(current().ink));
    g.setColour(juce::Colour(current().surface));
    g.drawRoundedRectangle(r.reduced(2.5f), radius - 2.f, 1.f);
}

juce::Component* windowFocus(const juce::Component& c)
{
    auto* peer = c.getPeer();
    if (peer == nullptr) return nullptr;
    auto* focused = peer->isFocused() ? juce::Component::getCurrentlyFocusedComponent() : peer->getLastFocusedSubcomponent();
    return focused == &peer->getComponent() ? nullptr : focused;
}

std::function<bool()> isKeyRepeat = platform::isKeyRepeat;

bool pressWithSpace(juce::Component& c, const juce::KeyPress& k)
{
    if (k != juce::KeyPress::spaceKey) return false;
    return isKeyRepeat() || c.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
}

void showKeyboardFocus(juce::Component& c)
{
    c.setHasFocusOutline(true);
    c.setMouseClickGrabsKeyboardFocus(false);
    static struct : juce::KeyListener
    {
        bool keyPressed(const juce::KeyPress& k, juce::Component* control) override { return pressWithSpace(*control, k); }
    } spaceListener;
    c.addKeyListener(&spaceListener);
}

namespace
{
// Drawable::replaceColour only matches a colour with its exact alpha; the icons also use ink at 5% / 50% (drag handle), so swap by RGB
// and keep each fill's alpha.
void recolour(juce::Drawable& d, juce::Colour from, juce::Colour to)
{
    auto swap = [&](juce::FillType f)
    {
        if (f.isColour() && f.colour.withAlpha((juce::uint8) 255) == from) f.setColour(to.withAlpha(f.colour.getAlpha()));
        return f;
    };
    if (auto* shape = dynamic_cast<juce::DrawableShape*>(&d))
    {
        shape->setFill(swap(shape->getFill()));
        shape->setStrokeFill(swap(shape->getStrokeFill()));
    }
    for (auto* child : d.getChildren())
        if (auto* c = dynamic_cast<juce::Drawable*>(child)) recolour(*c, from, to);
}
}

std::unique_ptr<juce::Drawable> icon(Icon i)
{
    using namespace MicChainAssets;
    // The SVGs are drawn in the light theme's ink; recolour them with the current one. Cached icons are rebuilt in lookAndFeelChanged.
    auto make = [](const char* data, int size)
    {
        auto d = juce::Drawable::createFromImageData(data, (size_t) size);
        if (d != nullptr && current().ink != ink) recolour(*d, juce::Colour(ink), juce::Colour(current().ink));
        return d;
    };
    switch (i)
    {
        case Icon::checkboxOn:  return make(checkboxon_svg, checkboxon_svgSize);
        case Icon::checkboxOff: return make(checkboxoff_svg, checkboxoff_svgSize);
        case Icon::dragHandle:  return make(draghandle_svg, draghandle_svgSize);
        case Icon::chevron:     return make(dropdownchevron_svg, dropdownchevron_svgSize);
        case Icon::edit:        return make(edit_svg, edit_svgSize);
        case Icon::remove:      return make(remove_svg, remove_svgSize);
        case Icon::question:    return make(question_svg, question_svgSize);
    }
    return nullptr;
}

HelpIcon::HelpIcon(const juce::String& tip) : drawable(icon(Icon::question))
{
    setTitle("Help");
    setTip(tip);
}

void HelpIcon::setTip(const juce::String& tip)
{
    setTooltip(tip);
    setDescription(tip); // screen readers get the same text
}

void HelpIcon::paint(juce::Graphics& g)
{
    if (drawable != nullptr)
        drawable->drawWithin(g, getLocalBounds().toFloat().withSizeKeepingCentre(iconSize, iconSize), juce::RectanglePlacement::centred, 1.f);
}
}
