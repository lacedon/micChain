#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <vector>
#include "AllocHook.h"
#include "ChainHarness.h"
#include "engine/NodeRegistry.h"
#include "nodes/CompressorNode.h"
using namespace micchain;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBlock = 48; // 1 ms
constexpr double kPi = 3.14159265358979323846;
constexpr float kSineRmsDb = -3.0103f; // RMS of a sine relative to its peak

float lin(float db) { return std::pow(10.f, db / 20.f); }
float db(float l) { return 20.f * std::log10(std::max(l, 1e-12f)); }
float curve(float x, float t, float r, float w) { return CompressorNode::staticCurveDb(x, t, r, w); }

struct Rig
{
    CompressorNode n;
    double phase = 0.0;
    Rig() { n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock); }

    void set(const char* id, float plain)
    {
        auto* p = n.apvts.getParameter(id);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(plain));
    }
    std::vector<float> feed(float freq, float amp, double ms)
    {
        const int total = (int) std::lround(ms * kSr / 1000.0) / kBlock * kBlock;
        std::vector<float> out;
        juce::AudioBuffer<float> b(1, kBlock);
        juce::MidiBuffer m;
        for (int done = 0; done < total; done += kBlock)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                b.setSample(0, i, amp * (float) std::sin(phase));
                phase += 2.0 * kPi * freq / kSr;
            }
            n.processBlock(b, m);
            for (int i = 0; i < kBlock; ++i) out.push_back(b.getSample(0, i));
        }
        return out;
    }
    float gr() const { return n.gainReductionMeter.gainReduction.load(); }
};

float peak(const std::vector<float>& o, double fromMs, double toMs)
{
    float p = 0.f;
    for (size_t i = (size_t) (fromMs * kSr / 1000.0); i < std::min(o.size(), (size_t) (toMs * kSr / 1000.0)); ++i)
        p = std::max(p, std::abs(o[i]));
    return p;
}
// gain (dB) of output vs input over the last 20 ms
float lastGainDb(const std::vector<float>& o, float amp)
{
    const double ms = (double) o.size() * 1000.0 / kSr;
    return db(peak(o, ms - 20.0, ms) / amp);
}
// Test setup: threshold -20, ratio 4, knee 0 unless a test says so, fast times, no makeup
void configure(Rig& r, float knee = 0.f)
{
    r.set("threshold", -20.f);
    r.set("ratio", 4.f);
    r.set("knee", knee);
    r.set("attack", 1.f);
    r.set("release", 50.f);
    r.set("makeup", 0.f);
}
}

TEST_CASE("compressor: identity, typeId, params with ranges and defaults, latency 0")
{
    Rig r;
    CHECK(r.n.getTypeId() == "compressor");
    CHECK(r.n.getLatencySamples() == 0);
    struct P { const char* id; double lo, hi, def; };
    const P ps[] = { { "threshold", -60, 0, -20 }, { "ratio", 1, 20, 4 },        { "knee", 0, 24, 6 },
                     { "attack", 0.1, 200, 10 },   { "release", 5, 2000, 100 },  { "makeup", 0, 24, 0 },
                     { "detector", 0, 1, 0 } };
    for (auto& p : ps)
    {
        INFO(p.id);
        auto* a = r.n.apvts.getParameter(p.id);
        REQUIRE(a != nullptr);
        CHECK_THAT(a->convertFrom0to1(0.f), WithinAbs(p.lo, 1e-3));
        CHECK_THAT(a->convertFrom0to1(1.f), WithinAbs(p.hi, 1e-3));
        CHECK_THAT(a->convertFrom0to1(a->getDefaultValue()), WithinAbs(p.def, 1e-3));
    }
}
TEST_CASE("compressor: staticCurveDb below the knee is identity")
{
    for (float ratio : { 2.f, 4.f, 20.f })
    {
        CHECK_THAT(curve(-50.f, -20.f, ratio, 6.f), WithinAbs(-50.0, 1e-4));
        CHECK_THAT(curve(-24.f, -20.f, ratio, 6.f), WithinAbs(-24.0, 1e-4)); // 2(x-T) = -8 < -6
        CHECK_THAT(curve(-30.f, -20.f, ratio, 0.f), WithinAbs(-30.0, 1e-4));
    }
}
TEST_CASE("compressor: staticCurveDb above the knee is T + (x-T)/R")
{
    for (float ratio : { 2.f, 4.f, 10.f, 20.f })
    {
        CHECK_THAT(curve(0.f, -20.f, ratio, 6.f), WithinAbs(-20.0 + 20.0 / ratio, 1e-4));
        CHECK_THAT(curve(-10.f, -20.f, ratio, 6.f), WithinAbs(-20.0 + 10.0 / ratio, 1e-4));
        CHECK_THAT(curve(-10.f, -20.f, ratio, 0.f), WithinAbs(-20.0 + 10.0 / ratio, 1e-4));
    }
}
TEST_CASE("compressor: staticCurveDb inside the knee follows the quadratic formula")
{
    // T=-20, W=10: knee spans -25..-15. y = x + (1/R-1)(x-T+W/2)^2/(2W)
    for (float ratio : { 2.f, 4.f, 8.f })
        for (float x : { -24.f, -22.f, -20.f, -18.f, -16.f })
        {
            const double e = x + (1.0 / ratio - 1.0) * std::pow(x + 20.0 + 5.0, 2.0) / 20.0;
            INFO("R=" << ratio << " x=" << x);
            CHECK_THAT(curve(x, -20.f, ratio, 10.f), WithinAbs(e, 1e-3));
        }
    // at the threshold with W=10, R=4: -20 + (-0.75)*25/20 = -20.9375
    CHECK_THAT(curve(-20.f, -20.f, 4.f, 10.f), WithinAbs(-20.9375, 1e-3));
}
TEST_CASE("compressor: staticCurveDb is continuous at the knee edges, hard knee and ratio 1")
{
    CHECK_THAT(curve(-25.f, -20.f, 4.f, 10.f), WithinAbs(-25.0, 1e-3));
    CHECK_THAT(curve(-15.f, -20.f, 4.f, 10.f), WithinAbs(-20.0 + 5.0 / 4.0, 1e-3));
    CHECK_THAT(curve(-20.f, -20.f, 4.f, 0.f), WithinAbs(-20.0, 1e-4)); // hard knee at threshold
    CHECK_THAT(curve(-20.01f, -20.f, 4.f, 0.f), WithinAbs(-20.01, 1e-3));
    CHECK_THAT(curve(-19.f, -20.f, 4.f, 0.f), WithinAbs(-19.75, 1e-4));
    for (float x : { -50.f, -20.f, -10.f, 0.f }) CHECK_THAT(curve(x, -20.f, 1.f, 6.f), WithinAbs(x, 1e-4));
}
TEST_CASE("compressor: peak mode steady-state output matches static curve (hard knee, ratios)")
{
    for (float ratio : { 2.f, 4.f, 10.f })
    {
        Rig r;
        configure(r);
        r.set("ratio", ratio);
        const float inDb = -8.f; // 12 dB over threshold
        auto o = r.feed(1000.f, lin(inDb), 500.0);
        INFO("ratio " << ratio);
        const double gr = 12.0 * (1.0 - 1.0 / ratio); // hard-knee formula, independent of staticCurveDb
        CHECK_THAT(lastGainDb(o, lin(inDb)), WithinAbs(-gr, 0.5));
        CHECK_THAT(r.gr(), WithinAbs(gr, 0.5));
    }
}
TEST_CASE("compressor: peak mode soft knee - level inside the knee is partially compressed")
{
    Rig r;
    configure(r, 10.f);
    const float inDb = -20.f; // at threshold, knee -25..-15
    auto o = r.feed(1000.f, lin(inDb), 500.0);
    const float expected = curve(inDb, -20.f, 4.f, 10.f) - inDb; // -0.9375
    CHECK_THAT(lastGainDb(o, lin(inDb)), WithinAbs(expected, 0.5));
    CHECK(r.gr() > 0.3f);
    CHECK_THAT(r.gr(), WithinAbs(-expected, 0.5));
}
TEST_CASE("compressor: level below threshold is untouched, GR ~ 0")
{
    Rig r;
    configure(r);
    auto o = r.feed(1000.f, lin(-40.f), 500.0);
    CHECK_THAT(lastGainDb(o, lin(-40.f)), WithinAbs(0.0, 0.1));
    CHECK_THAT(r.gr(), WithinAbs(0.0, 0.1));
}
TEST_CASE("compressor: RMS mode steady-state matches static curve at the RMS level")
{
    Rig r;
    configure(r);
    r.set("detector", 1.f);
    const float peakDb = -2.f, rmsDb = peakDb + kSineRmsDb; // ~ -5.01 dB RMS, 15 dB over threshold
    auto o = r.feed(1000.f, lin(peakDb), 500.0);
    const float grExp = 0.75f * (rmsDb + 20.f); // hard-knee formula, ~11.24 dB
    CHECK_THAT(lastGainDb(o, lin(peakDb)), WithinAbs(-grExp, 0.5));
    CHECK_THAT(r.gr(), WithinAbs(grExp, 0.5));
}
TEST_CASE("compressor: RMS detector reads ~3 dB lower than Peak for a sine")
{
    Rig p, q;
    configure(p);
    configure(q);
    q.set("detector", 1.f);
    p.feed(1000.f, lin(-8.f), 500.0);
    q.feed(1000.f, lin(-8.f), 500.0);
    // hard knee, R=4: GR = 0.75*(level-T); a 3 dB lower level -> 2.26 dB less GR
    CHECK_THAT(p.gr() - q.gr(), WithinAbs(0.75 * 3.0103, 0.4));
}
TEST_CASE("compressor: ratio 1 is unity (null within 1e-4 after settling)")
{
    Rig r;
    configure(r, 6.f);
    r.set("ratio", 1.f);
    r.feed(1000.f, lin(-3.f), 200.0);
    const float a = lin(-3.f);
    juce::AudioBuffer<float> b(1, kBlock), ref(1, kBlock);
    juce::MidiBuffer m;
    float maxErr = 0.f;
    for (int k = 0; k < 20; ++k)
    {
        for (int i = 0; i < kBlock; ++i)
        {
            const float s = a * (float) std::sin(r.phase);
            r.phase += 2.0 * kPi * 1000.0 / kSr;
            b.setSample(0, i, s);
            ref.setSample(0, i, s);
        }
        r.n.processBlock(b, m);
        for (int i = 0; i < kBlock; ++i) maxErr = std::max(maxErr, std::abs(b.getSample(0, i) - ref.getSample(0, i)));
    }
    CHECK(maxErr < 1e-4f);
    CHECK_THAT(r.gr(), WithinAbs(0.0, 0.01));
    CHECK(r.n.apvts.getParameter("ratio") != nullptr); // fails on stub: params must exist
}
TEST_CASE("compressor: attack - GR after one attack time is ~63% of final, not instant, not yet complete")
{
    Rig r;
    configure(r);
    r.set("attack", 50.f);
    r.feed(1000.f, lin(-50.f), 300.0);           // settle quiet
    const float inDb = -8.f;
    const float finalGr = inDb - curve(inDb, -20.f, 4.f, 0.f); // 9 dB
    r.feed(1000.f, lin(inDb), 50.0);             // one attack time constant
    const float gr1 = r.gr();
    CHECK(gr1 > 0.45f * finalGr);
    CHECK(gr1 < 0.80f * finalGr);
    r.feed(1000.f, lin(inDb), 400.0);            // 9 time constants
    CHECK_THAT(r.gr(), WithinAbs(finalGr, 0.5));
}
TEST_CASE("compressor: release - GR falls to ~37% of its value after one release time")
{
    Rig r;
    configure(r);
    r.set("release", 200.f);
    const float inDb = -8.f;
    const float finalGr = inDb - curve(inDb, -20.f, 4.f, 0.f);
    r.feed(1000.f, lin(inDb), 300.0);
    REQUIRE_THAT(r.gr(), WithinAbs(finalGr, 0.5));
    r.feed(1000.f, lin(-50.f), 200.0);           // one release time constant
    const float gr1 = r.gr();
    CHECK(gr1 > 0.20f * finalGr);
    CHECK(gr1 < 0.55f * finalGr);
    r.feed(1000.f, lin(-50.f), 2000.0);
    CHECK_THAT(r.gr(), WithinAbs(0.0, 0.2));
}
TEST_CASE("compressor: makeup gain adds to output but not to GR meter")
{
    Rig r;
    configure(r);
    r.set("makeup", 6.f);
    auto o = r.feed(1000.f, lin(-8.f), 500.0);
    CHECK_THAT(lastGainDb(o, lin(-8.f)), WithinAbs(-9.0 + 6.0, 0.5));
    CHECK_THAT(r.gr(), WithinAbs(9.0, 0.5));
    // below threshold: pure makeup
    o = r.feed(1000.f, lin(-40.f), 500.0);
    CHECK_THAT(lastGainDb(o, lin(-40.f)), WithinAbs(6.0, 0.5));
}
TEST_CASE("compressor: changing makeup makes no step")
{
    for (double gain : { 1.0, 6.0, 24.0 }) // up and down
        for (int moves : { 1, 30 })
        {
            auto c = test::chainOf(std::make_unique<CompressorNode>());
            c->prepare(test::kSr, test::kBlock);
            INFO(gain << " dB in " << moves << " moves");
            CHECK(test::worstStep(*c, [&](double t) { test::set(*c->node(0), "makeup", gain * t); }, moves) <= 1.3f);
        }
}
TEST_CASE("compressor: makeup takes 20 ms at every sample rate")
{
    for (double sr : { 44100.0, 192000.0 })
    {
        CompressorNode n;
        test::set(n, "threshold", 0);
        n.prepare(sr, 1);
        test::set(n, "makeup", 24);
        juce::AudioBuffer<float> b(1, 1); juce::MidiBuffer m;
        auto next = [&] { b.setSample(0, 0, 0.01f); n.processBlock(b, m); return b.getSample(0, 0); };
        const int length = (int) (0.02 * sr);
        float last = 0.f;
        for (int i = 1; i < length; ++i) last = next();
        INFO(sr << " Hz");
        CHECK(last < 0.01f * lin(24.f) * 0.9999f);
        CHECK_THAT(next(), WithinAbs(0.01f * lin(24.f), 1e-6));
    }
}
TEST_CASE("compressor: makeup applies from the first sample after prepare and after a bypass")
{
    auto fresh = test::chainOf(std::make_unique<CompressorNode>()), used = test::chainOf(std::make_unique<CompressorNode>());
    auto& n = *used->node(0);
    test::set(n, "makeup", 24);
    used->prepare(test::kSr, test::kBlock);
    test::Tone before { *used };
    before.run(4800);
    test::set(n, "makeup", 6);
    test::set(*fresh->node(0), "makeup", 6);
    used->prepare(test::kSr, test::kBlock);
    fresh->prepare(test::kSr, test::kBlock);
    test::Tone a { *used }, b { *fresh };
    a.run(4800); b.run(4800);
    CHECK(a.out == b.out);

    test::set(n, "makeup", 24);
    a.run(4800);
    n.setBypassed(true);
    a.run(4800);
    test::set(n, "makeup", 0);
    n.setBypassed(false);
    const auto from = a.out.size();
    a.run(4800);
    for (size_t i = from; i < a.out.size(); ++i) REQUIRE(std::abs(a.out[i]) <= std::abs(a.in[i])); // no trace of the 24 dB
}
TEST_CASE("compressor: parameters set via apvts are picked up by processBlock")
{
    Rig r;
    configure(r);
    auto o = r.feed(1000.f, lin(-8.f), 400.0);
    CHECK_THAT(lastGainDb(o, lin(-8.f)), WithinAbs(-9.0, 0.5));
    r.set("threshold", -40.f); // 32 over, R4 -> GR 24
    o = r.feed(1000.f, lin(-8.f), 600.0);
    CHECK_THAT(lastGainDb(o, lin(-8.f)), WithinAbs(-24.0, 0.7));
    r.set("ratio", 2.f);       // GR 16
    o = r.feed(1000.f, lin(-8.f), 600.0);
    CHECK_THAT(lastGainDb(o, lin(-8.f)), WithinAbs(-16.0, 0.7));
}
TEST_CASE("compressor: silence gives no NaN/denormals, GR returns to 0")
{
    Rig r;
    configure(r);
    r.feed(1000.f, lin(-3.f), 200.0);
    auto o = r.feed(1000.f, 0.f, 3000.0);
    for (float x : o)
    {
        REQUIRE(std::isfinite(x));
        REQUIRE(std::fpclassify(x) != FP_SUBNORMAL);
    }
    CHECK(std::isfinite(r.gr()));
    CHECK_THAT(r.gr(), WithinAbs(0.0, 0.05));
    r.set("detector", 1.f);
    o = r.feed(1000.f, 0.f, 500.0);
    for (float x : o) REQUIRE(std::isfinite(x));
    CHECK(std::isfinite(r.gr()));
    CHECK(r.gr() >= 0.f);
}
TEST_CASE("compressor: no allocations in processBlock after prepare (incl. param changes, both detectors)")
{
    Rig r;
    configure(r);
    r.feed(1000.f, lin(-3.f), 50.0);
    juce::AudioBuffer<float> b(1, kBlock);
    juce::MidiBuffer m;
    // refill each block: processing in place would converge the level to the threshold and GR to 0
    auto fill = [&] { for (int i = 0; i < kBlock; ++i) b.setSample(0, i, lin(-3.f) * (float) std::sin(0.13 * i)); };
    allochook::NoAlloc g;
    for (int k = 0; k < 500; ++k) fill(), r.n.processBlock(b, m);
    r.set("detector", 1.f);
    r.set("threshold", -30.f);
    for (int k = 0; k < 500; ++k) fill(), r.n.processBlock(b, m);
    CHECK(g.count() == 0);
    CHECK(r.gr() > 5.f); // actually compressing (guards against stub passing vacuously)
}
TEST_CASE("registry: builtIn creates compressor with display name Compressor")
{
    auto& reg = NodeRegistry::builtIn();
    auto ids = reg.ids();
    CHECK(std::find(ids.begin(), ids.end(), juce::String("compressor")) != ids.end());
    CHECK(reg.displayName("compressor") == "Compressor");
    auto n = reg.create("compressor");
    REQUIRE(n != nullptr);
    CHECK(n->getTypeId() == "compressor");
    CHECK(n->getLatencySamples() == 0);
}
