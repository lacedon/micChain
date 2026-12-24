#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <vector>
#include "AllocHook.h"
#include "engine/NodeRegistry.h"
#include "nodes/DeEsserNode.h"
using namespace micchain;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double kPi = 3.14159265358979323846;

double lin(double db) { return std::pow(10.0, db / 20.0); }
double db(double l) { return 20.0 * std::log10(std::max(l, 1e-12)); }

struct Tone { double hz, dbfs; };

std::vector<float> tones(std::initializer_list<Tone> ts, double sr, double ms = 500.0)
{
    std::vector<float> x((size_t) std::lround(ms * sr / 1000.0), 0.f);
    for (auto t : ts)
        for (size_t i = 0; i < x.size(); ++i)
            x[i] += (float) (lin(t.dbfs) * std::sin(2.0 * kPi * t.hz * (double) i / sr));
    return x;
}
// level (dBFS peak) of one frequency over the last 100 ms
double levelDb(const std::vector<float>& x, double hz, double sr)
{
    const size_t n = (size_t) std::lround(0.1 * sr);
    double s = 0, c = 0;
    for (size_t i = x.size() - n; i < x.size(); ++i)
    {
        const double p = 2.0 * kPi * hz * (double) i / sr;
        s += x[i] * std::sin(p);
        c += x[i] * std::cos(p);
    }
    return db(2.0 * std::sqrt(s * s + c * c) / (double) n);
}

struct Rig
{
    DeEsserNode n;
    double sr;
    int block;
    explicit Rig(double sampleRate = 48000.0, int blockSize = 48) : sr(sampleRate), block(blockSize) { prepare(); }
    void prepare() { n.setPlayConfigDetails(1, 1, sr, block); n.prepareToPlay(sr, block); }
    void set(const char* id, float plain)
    {
        auto* p = n.apvts.getParameter(id);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(plain));
    }
    std::vector<float> run(std::vector<float> x)
    {
        juce::MidiBuffer m;
        for (size_t at = 0; at < x.size(); at += (size_t) block)
        {
            float* ch[] = { x.data() + at };
            juce::AudioBuffer<float> b(ch, 1, (int) std::min((size_t) block, x.size() - at));
            n.processBlock(b, m);
        }
        return x;
    }
    float gr() const { return n.gainReductionMeter.gainReduction.load(); }
};
}

TEST_CASE("de-esser: identity, params with ranges and defaults, latency 0")
{
    Rig r;
    CHECK(r.n.getTypeId() == "deesser");
    CHECK(r.n.getLatencySamples() == 0);
    CHECK(r.n.getParameters().size() == 3);
    struct P { const char* id; const char* unit; double lo, hi, def; };
    const P ps[] = { { "frequency", "Hz", 4000, 10000, 6300 }, { "threshold", "dB", -60, 0, -35 }, { "range", "dB", 0, 24, 6 } };
    for (auto& p : ps)
    {
        INFO(p.id);
        auto* a = r.n.apvts.getParameter(p.id);
        REQUIRE(a != nullptr);
        CHECK(a->getLabel() == p.unit);
        CHECK_THAT(a->convertFrom0to1(0.f), WithinAbs(p.lo, 1e-3));
        CHECK_THAT(a->convertFrom0to1(1.f), WithinAbs(p.hi, 1e-3));
        CHECK_THAT(a->convertFrom0to1(a->getDefaultValue()), WithinAbs(p.def, 1e-3));
    }
}
TEST_CASE("de-esser: below threshold and range 0 are bit-exact")
{
    Rig r;
    const auto quiet = tones({ { 300, -12 }, { 6300, -40 } }, r.sr);
    CHECK(r.run(quiet) == quiet);
    CHECK(r.gr() == 0.f);

    Rig off;
    off.set("range", 0.f);
    const auto loud = tones({ { 6300, 0 } }, off.sr);
    CHECK(off.run(loud) == loud);
    CHECK(off.gr() == 0.f);
}
TEST_CASE("de-esser: a loud band is reduced 4:1")
{
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        INFO(sr);
        Rig r(sr);
        r.set("range", 24.f);
        const auto o = r.run(tones({ { 6300, -18 } }, sr));
        CHECK_THAT(r.gr(), WithinAbs(12.75, 0.3));
        CHECK_THAT(-18.0 - levelDb(o, 6300, sr), WithinAbs(12.75, 0.3));
    }
}
TEST_CASE("de-esser: reduction never exceeds range")
{
    Rig r;
    const auto o = r.run(tones({ { 6300, 0 } }, r.sr));
    CHECK_THAT(r.gr(), WithinAbs(6.0, 0.1));
    CHECK_THAT(-levelDb(o, 6300, r.sr), WithinAbs(6.0, 0.1));
}
TEST_CASE("de-esser: speech range is untouched while the band is cut")
{
    Rig r;
    r.set("range", 12.f);
    const auto o = r.run(tones({ { 300, -12 }, { 6300, -12 } }, r.sr));
    CHECK_THAT(levelDb(o, 300, r.sr), WithinAbs(-12.0, 0.1));
    CHECK_THAT(levelDb(o, 6300, r.sr), WithinAbs(-24.0, 0.2));
}
TEST_CASE("de-esser: a 1 kHz tone does not trigger it")
{
    Rig r;
    const auto x = tones({ { 1000, -16 } }, r.sr); // -12 reaches the threshold through the band-pass skirt
    CHECK(r.run(x) == x);
    CHECK(r.gr() == 0.f);
}
TEST_CASE("de-esser: frequency moves the band")
{
    auto gr = [](float frequency, double hz)
    {
        Rig r;
        r.set("range", 24.f);
        r.set("frequency", frequency);
        r.prepare(); // start on the new frequency, no glide
        r.run(tones({ { hz, -12 } }, r.sr));
        return r.gr();
    };
    CHECK(gr(5000.f, 5000) >= gr(8000.f, 5000) + 4.f);
    CHECK(gr(8000.f, 8000) >= gr(5000.f, 8000) + 4.f);
}
TEST_CASE("de-esser: attack and release")
{
    Rig r;
    r.set("range", 12.f);
    r.run(tones({ { 6300, -6 } }, r.sr, 10.0));
    CHECK(r.gr() > 11.f);
    r.run(tones({}, r.sr, 400.0));
    CHECK(r.gr() < 0.5f);
    const auto o = r.run(tones({}, r.sr, 1000.0));
    CHECK(r.gr() == 0.f);
    for (float x : o) { REQUIRE(std::isfinite(x)); REQUIRE(std::fpclassify(x) != FP_SUBNORMAL); }
}
TEST_CASE("de-esser: attack, detector hold and release times")
{
    Rig r;
    r.set("range", 12.f);
    r.run(tones({ { 6300, -6 } }, r.sr, 1.0));
    CHECK(r.gr() > 6.f); // attack about 1 ms: well on the way, not there yet
    CHECK(r.gr() < 9.f);
    r.run(tones({ { 6300, -6 } }, r.sr, 100.0));
    r.run(tones({}, r.sr, 10.0));
    CHECK(r.gr() > 11.5f); // the detector holds for a few ms
    r.run(tones({}, r.sr, 90.0));
    CHECK(r.gr() > 1.8f); // 100 ms after the end: 5 ms detector decay, then 50 ms release
    CHECK(r.gr() < 2.4f);
}
TEST_CASE("de-esser: result does not depend on block size; prepare resets")
{
    const auto x = tones({ { 300, -12 }, { 6300, -12 } }, 48000.0);
    Rig a, b(48000.0, 512), c(48000.0, 1);
    const auto out = a.run(x);
    CHECK(out != x);
    CHECK(b.run(x) == out);
    CHECK(c.run(x) == out);
    a.prepare();
    CHECK(a.run(x) == out);
}
TEST_CASE("de-esser: a frequency change glides instead of jumping")
{
    Rig a, b;
    a.set("range", 24.f); b.set("range", 24.f);
    const auto x = tones({ { 6300, -6 } }, a.sr, 200.0);
    const std::vector<float> head(x.begin(), x.begin() + 4800), next(x.begin() + 4800, x.begin() + 4848);
    a.run(head); b.run(head);
    b.set("frequency", 10000.f);
    const auto same = a.run(next), moved = b.run(next);
    float diff = 0.f;
    for (size_t i = 0; i < same.size(); ++i) diff = std::max(diff, std::abs(same[i] - moved[i]));
    CHECK(diff < 0.05f); // 1 ms after a jump across the range
    b.run(x);
    CHECK(b.gr() < a.gr() - 1.f); // and it does arrive

    Rig c;
    c.set("range", 24.f);
    c.set("frequency", 10000.f);
    c.prepare();
    c.run(head);
    c.set("frequency", 6300.f);
    c.run(std::vector<float>(x.begin() + 4800, x.begin() + 4800 + 1440));
    CHECK_THAT(c.gr(), WithinAbs(a.gr(), 0.3)); // there within 30 ms
}
TEST_CASE("de-esser: filter and envelope recover from bad input")
{
    Rig r;
    r.set("range", 24.f);
    auto bad = tones({ { 6300, -18 } }, r.sr, 100.0);
    bad[10] = std::numeric_limits<float>::quiet_NaN();
    bad[500] = std::numeric_limits<float>::infinity();
    bad[900] = -std::numeric_limits<float>::infinity();
    bad[1300] = 3e38f;
    for (float x : r.run(bad)) REQUIRE(std::isfinite(x));
    const auto o = r.run(tones({ { 6300, -18 } }, r.sr));
    CHECK_THAT(r.gr(), WithinAbs(12.75, 0.3));
    CHECK_THAT(levelDb(o, 6300, r.sr), WithinAbs(-30.75, 0.3));
}
TEST_CASE("de-esser: no allocations, incl. frequency change")
{
    Rig r;
    juce::AudioBuffer<float> b(1, 48);
    juce::MidiBuffer m;
    auto fill = [&] { for (int i = 0; i < 48; ++i) b.setSample(0, i, (float) (lin(-6) * std::sin(2.0 * kPi * i / 8.0))); };
    allochook::NoAlloc g;
    for (int k = 0; k < 500; ++k)
    {
        if (k == 250) r.set("frequency", 5000.f);
        fill();
        r.n.processBlock(b, m);
    }
    CHECK(g.count() == 0);
    CHECK(r.gr() > 3.f);
}
TEST_CASE("registry: builtIn creates deesser with display name De-esser")
{
    auto& reg = NodeRegistry::builtIn();
    auto ids = reg.ids();
    CHECK(std::find(ids.begin(), ids.end(), juce::String("deesser")) != ids.end());
    CHECK(reg.displayName("deesser") == "De-esser");
    auto n = reg.create("deesser");
    REQUIRE(n != nullptr);
    CHECK(n->getTypeId() == "deesser");
    CHECK(n->getLatencySamples() == 0);
}
