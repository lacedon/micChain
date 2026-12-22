#include "ui/Theme.h"
#include "MicChainAssets.h"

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
                  juce::Colour valueColour, bool alignRight, float size)
{
    const auto bold = font(size, true);
    // Right-aligned ("CPU: 2.8%"): Figma's value glyphs are ~2 px narrower, so its key sits further right; split the difference
    // (key 1 px right, gap 1 px tighter) so the key lands within 1 px without the pair looking cramped.
    const float keyW = juce::GlyphArrangement::getStringWidth(bold, key + " ") - (alignRight ? 1.f : 0.f);
    if (alignRight) area = area.withLeft(juce::jmax(area.getX(), area.getRight() - keyValueWidth(key, value, size) + 1.f));
    g.setColour(juce::Colour(ink));
    g.setFont(bold);
    g.drawText(key, area.withWidth(juce::jmin(keyW, area.getWidth())), juce::Justification::centredLeft, true);
    g.setColour(valueColour);
    g.setFont(font(size));
    g.drawText(value, area.withTrimmedLeft(keyW), juce::Justification::centredLeft, true);
}

void drawMeterBar(juce::Graphics& g, juce::Rectangle<float> area, float level01, juce::Colour fill)
{
    const float r = area.getHeight() * 0.5f;
    g.setColour(juce::Colour(ink));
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

std::unique_ptr<juce::Drawable> icon(Icon i)
{
    using namespace MicChainAssets;
    auto make = [](const char* data, int size) { return juce::Drawable::createFromImageData(data, (size_t) size); };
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
