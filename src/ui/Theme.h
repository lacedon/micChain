#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <memory>
#include <optional>

// MicChain design tokens and small drawing helpers (docs/redesign/REDESIGN_PLAN.md §2).
//
//   Colours   theme::surface, ink, sidebar, accent, danger, select, meterIn, meterOut, meterGr, watermark, sliderTrack,
//             hover, pressed  -- constexpr ARGB juce::uint32; use juce::Colour (theme::ink).
//   Metrics   theme::radius (4), fontBody / fontLabel (12), fontCta (16), fontTitle (24), fontWatermark (48).
//   Fonts     theme::font (size, bold)        -> bundled Inter at Figma px size (point height), works without the LookAndFeel.
//   Shadows   theme::tileShadow(), dragShadow(), ctaShadow(), sidebarEdgeShadow() -> juce::DropShadow
//             theme::drawShadow (g, rect, shadow [, radius])   outer shadow of a rounded rect (draw before the fill)
//   Painting  theme::drawKeyValue (g, area, "Input:", "Test mic" [, valueColour, alignRight]) bold key + regular value,
//             value truncated with an ellipsis; keyValueWidth() for layout.
//             theme::drawMeterBar (g, area, level01, colour)  8 px round-capped bar over an ink track
//             theme::drawSelection (g, rect)                  2 px select inner stroke (the select @25% fill is the tile's own)
//   Icons     theme::icon (theme::Icon::edit) -> fresh juce::Drawable from the bundled SVGs (cache it in your component),
//             then d->drawWithin (g, area, juce::RectanglePlacement::centred, opacity).
//             theme::HelpIcon (tip)  "?" icon component with a tooltip.
namespace micchain::theme
{
constexpr juce::uint32 surface     = 0xffb6bfc1;
constexpr juce::uint32 ink         = 0xff253122;
constexpr juce::uint32 sidebar     = 0xff929c99; // ink @25% over surface
constexpr juce::uint32 accent      = 0xfff15a30;
constexpr juce::uint32 danger      = 0xffff0000;
constexpr juce::uint32 select      = 0xfff8ed43;
constexpr juce::uint32 meterIn     = 0xfff8ed43;
constexpr juce::uint32 meterOut    = 0xfff48067;
constexpr juce::uint32 meterGr     = 0xff00908a;
constexpr juce::uint32 watermark   = 0x40253122; // ink @25%
constexpr juce::uint32 sliderTrack = 0x80253122; // ink @50%
constexpr juce::uint32 hover       = 0x1a253122; // ink @10%
constexpr juce::uint32 pressed     = 0x33253122; // ink @20%

// Label on the orange Add Chain button: the dark green in every theme (issue #7: buttons stay as they are).
constexpr juce::uint32 onAccent    = 0xff253122;

// The themed colours. The constants above are the light values; dark swaps surface and ink and derives the rest from the new ink.
// accent, danger, select, meter* and onAccent are not themed.
enum class ThemeMode { light, dark, automatic }; // automatic follows the OS appearance
struct Palette { juce::uint32 surface, ink, sidebar, watermark, sliderTrack, hover, pressed; };
const Palette& light();
const Palette& dark();
const Palette& resolve(ThemeMode, bool osIsDark);
// The palette the UI paints with (light until setCurrent). Set on the message thread; MicChainLookAndFeel::applyPalette calls it.
const Palette& current();
void setCurrent(const Palette&); // the palette must outlive its use: pass light() / dark() / resolve(...)

constexpr float radius = 4.f;
constexpr float fontBody = 12.f, fontLabel = 12.f, fontCta = 16.f, fontTitle = 24.f, fontWatermark = 48.f;
constexpr float disabledAlpha = 0.5f;

juce::Typeface::Ptr typeface(bool bold);
juce::Font font(float size, bool bold = false);

inline juce::DropShadow tileShadow()        { return { juce::Colours::black.withAlpha(0.25f), 4, { 0, 2 } }; }
inline juce::DropShadow dragShadow()        { return { juce::Colours::black.withAlpha(0.35f), 8, { 0, 4 } }; }
inline juce::DropShadow ctaShadow()         { return { juce::Colour(onAccent).withAlpha(0.25f), 4, { 2, 4 } }; }
// Shadows stay dark in every theme (onAccent = the original ink).
// Figma "2 0 4 ink @50%", fitted to the reference pixels (JUCE's box blur radius is not Figma's blur).
inline juce::DropShadow sidebarEdgeShadow() { return { juce::Colour(onAccent).withAlpha(0.6f), 1, { 1, 0 } }; }
void drawShadow(juce::Graphics&, juce::Rectangle<float>, const juce::DropShadow&, float cornerRadius = radius);

float keyValueWidth(const juce::String& key, const juce::String& value, float size = fontBody);
// Draws "key value" (one space between) vertically centred in `area`; the value is ellipsised if it does not fit.
void drawKeyValue(juce::Graphics&, juce::Rectangle<float> area, const juce::String& key, const juce::String& value,
                  std::optional<juce::Colour> valueColour = std::nullopt, bool alignRight = false, float size = fontBody);
void drawMeterBar(juce::Graphics&, juce::Rectangle<float> area, float level01, juce::Colour fill);
void drawSelection(juce::Graphics&, juce::Rectangle<float>, float cornerRadius = radius, juce::Colour = juce::Colour(select));
// Keyboard focus: a 2 px ink stroke inside the rect with a 1 px surface line inside that. It stands out on every background
// in both themes; select yellow hardly does on the light one.
void drawFocusRing(juce::Graphics&, juce::Rectangle<float>);
constexpr int focusRingOutset = 3; // from the edge of a control to the outer edge of its ring
// Call it once for every button, checkbox and dropdown: a ring while the control has the keyboard focus
// (MicChainLookAndFeel::createFocusOutlineForComponent). A click does not focus it, so mouse users see no ring.
// Space then does what Return does.
void showKeyboardFocus(juce::Component&);
// The control in c's window that has the keyboard focus, or gets it back with the window. nullptr: none, or the window itself.
juce::Component* windowFocus(const juce::Component& c);
// Presses a focused control if the key is Space without a modifier; false for every other key. A held Space presses once.
bool pressWithSpace(juce::Component&, const juce::KeyPress&);
extern std::function<bool()> isKeyRepeat; // platform::isKeyRepeat; tests replace it

enum class Icon { checkboxOn, checkboxOff, dragHandle, chevron, edit, remove, question };
std::unique_ptr<juce::Drawable> icon(Icon);

// The "?" help icon (13 px, centred in its bounds) whose tooltip explains the thing next to it. Give it a 16 x 16 box
// centred on the text line it follows.
class HelpIcon : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr float iconSize = 13.f;
    static constexpr int size = 16;
    explicit HelpIcon(const juce::String& tip = {});
    void setTip(const juce::String&);
    void paint(juce::Graphics&) override;
    void lookAndFeelChanged() override { drawable = theme::icon(Icon::question); repaint(); }

private:
    std::unique_ptr<juce::Drawable> drawable;
};
}
