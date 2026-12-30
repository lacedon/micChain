#include <catch2/catch_test_macros.hpp>
#include "ui/Theme.h"
using namespace micchain;

namespace
{
bool near(juce::uint32 a, juce::uint32 b, int tol = 1)
{
    const juce::Colour x(a), y(b);
    return std::abs(x.getRed() - y.getRed()) <= tol && std::abs(x.getGreen() - y.getGreen()) <= tol
        && std::abs(x.getBlue() - y.getBlue()) <= tol && x.getAlpha() == y.getAlpha();
}
}

TEST_CASE("palette: light is today's colour scheme")
{
    const auto& p = theme::light();
    CHECK(p.surface == theme::surface);
    CHECK(p.ink == theme::ink);
    CHECK(p.sidebar == theme::sidebar);
    CHECK(p.watermark == theme::watermark);
    CHECK(p.sliderTrack == theme::sliderTrack);
    CHECK(p.hover == theme::hover);
    CHECK(p.pressed == theme::pressed);
}

TEST_CASE("palette: dark swaps surface and ink (issue #7)")
{
    const auto& d = theme::dark();
    CHECK(d.surface == 0xff253122);
    CHECK(d.ink == 0xffb6bfc1);
    CHECK(d.surface == theme::ink);
    CHECK(d.ink == theme::surface);
}

TEST_CASE("palette: dark derived colours follow the new ink, like light's follow its ink")
{
    const auto& d = theme::dark();
    CHECK(near(d.sidebar, 0xff495549));                       // new ink @25% over the new surface (light: 0xff929c99)
    CHECK(d.watermark   == ((0x40u << 24) | (d.ink & 0xffffff)));
    CHECK(d.sliderTrack == ((0x80u << 24) | (d.ink & 0xffffff)));
    CHECK(d.hover       == ((0x1au << 24) | (d.ink & 0xffffff)));
    CHECK(d.pressed     == ((0x33u << 24) | (d.ink & 0xffffff)));
}

TEST_CASE("palette: light's derived alphas also use light's ink")
{
    const auto& l = theme::light();
    CHECK(l.watermark   == ((0x40u << 24) | (l.ink & 0xffffff)));
    CHECK(l.sliderTrack == ((0x80u << 24) | (l.ink & 0xffffff)));
    CHECK(l.hover       == ((0x1au << 24) | (l.ink & 0xffffff)));
    CHECK(l.pressed     == ((0x33u << 24) | (l.ink & 0xffffff)));
}

TEST_CASE("palette: the buttons, meters, selection and danger colours are not themed")
{
    // They are plain constants, not palette members: nothing to swap, so both themes share them by construction.
    static_assert(theme::accent == 0xfff15a30);
    static_assert(theme::meterIn == 0xfff8ed43 && theme::meterOut == 0xfff48067 && theme::meterGr == 0xff00908a);
    static_assert(theme::select == 0xfff8ed43 && theme::danger == 0xffff0000);
    // The label on the orange button stays the dark green in both themes.
    static_assert(theme::onAccent == 0xff253122);
    CHECK(theme::onAccent == theme::light().ink);
    CHECK(theme::onAccent == theme::dark().surface);
}

TEST_CASE("palette: resolve(mode, osIsDark) picks the palette")
{
    using M = theme::ThemeMode;
    CHECK(&theme::resolve(M::light, false) == &theme::light());
    CHECK(&theme::resolve(M::light, true) == &theme::light());
    CHECK(&theme::resolve(M::dark, false) == &theme::dark());
    CHECK(&theme::resolve(M::dark, true) == &theme::dark());
    CHECK(&theme::resolve(M::automatic, false) == &theme::light());
    CHECK(&theme::resolve(M::automatic, true) == &theme::dark());
}

TEST_CASE("palette: the focus ring is 2 px ink with a 1 px surface line inside and stands out in both themes (#124)")
{
    const struct Restore { ~Restore() { theme::setCurrent(theme::light()); } } restore;
    const auto luminance = [](juce::Colour c)
    {
        const auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * lin(c.getFloatRed()) + 0.7152f * lin(c.getFloatGreen()) + 0.0722f * lin(c.getFloatBlue());
    };
    for (auto* p : { &theme::light(), &theme::dark() })
        for (auto background : { p->surface, p->sidebar })
        {
            theme::setCurrent(*p);
            juce::Image img(juce::Image::ARGB, 40, 20, true, juce::SoftwareImageType());
            juce::Graphics g(img);
            g.fillAll(juce::Colour(background));
            theme::drawFocusRing(g, img.getBounds().toFloat());
            CHECK(img.getPixelAt(20, 0).getARGB() == p->ink);
            CHECK(img.getPixelAt(20, 1).getARGB() == p->ink);
            CHECK(img.getPixelAt(20, 2).getARGB() == p->surface);
            CHECK(img.getPixelAt(20, 3).getARGB() == background);
            const float a = luminance(img.getPixelAt(20, 0)), b = luminance(juce::Colour(background));
            CHECK((juce::jmax(a, b) + 0.05f) / (juce::jmin(a, b) + 0.05f) >= 3.f);
        }
}
