#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <vector>
#include "AllocHook.h"
#include "engine/NodeRegistry.h"
#include "nodes/BuiltInNodes.h"
#include "nodes/GateNode.h"
using namespace micchain;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBlock = 48; // 1 ms
constexpr double kPi = 3.14159265358979323846;

float lin(float db) { return std::pow(10.f, db / 20.f); }
float db(float l) { return 20.f * std::log10(std::max(l, 1e-12f)); }

struct Rig
{
    GateNode n;
    double phase = 0.0;
    Rig() { n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock); }

    void set(const char* id, float plain)
    {
        auto* p = n.apvts.getParameter(id);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(plain));
    }
    // Feeds a sine (amp linear peak; amp 0 = silence) for `ms`; returns the output.
    std::vector<float> feed(float freq, float amp, double ms)
    {
        const int total = (int) std::lround(ms * kSr / 1000.0) / kBlock * kBlock;
        std::vector<float> out;
        out.reserve((size_t) total);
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

// Peak of out[fromMs, toMs)
float peak(const std::vector<float>& o, double fromMs, double toMs)
{
    float p = 0.f;
    for (size_t i = (size_t) (fromMs * kSr / 1000.0); i < std::min(o.size(), (size_t) (toMs * kSr / 1000.0)); ++i)
        p = std::max(p, std::abs(o[i]));
    return p;
}
// Output level of the last 20 ms relative to input amp, in dB (0 = unity, -range = closed)
float lastGainDb(const std::vector<float>& o, float amp)
{
    const double ms = (double) o.size() * 1000.0 / kSr;
    return db(peak(o, ms - 20.0, ms) / amp);
}

// Test setup: threshold -30 dB, range 30, attack 1, hold 50, release 50, hysteresis 4; gate closed
void configure(Rig& r)
{
    r.set("threshold", -30.f);
    r.set("range", 30.f);
    r.set("attack", 1.f);
    r.set("hold", 50.f);
    r.set("release", 50.f);
    r.set("hysteresis", 4.f);
}
void closeGate(Rig& r) { r.feed(1000.f, 0.f, 600.0); }
}

TEST_CASE("gate: identity, typeId, params with ranges and defaults, latency 0")
{
    Rig r;
    CHECK(r.n.getTypeId() == "gate");
    CHECK(r.n.getLatencySamples() == 0);
    struct P { const char* id; double lo, hi, def; };
    const P ps[] = { { "threshold", -80, 0, -50 },   { "range", 0, 80, 40 },     { "attack", 0.1, 50, 1 },
                     { "hold", 0, 500, 50 },         { "release", 5, 1000, 100 }, { "hysteresis", 0, 12, 4 } };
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
TEST_CASE("gate: signal well above threshold passes at ~unity after attack, GR ~ 0")
{
    Rig r;
    configure(r);
    closeGate(r);
    auto o = r.feed(1000.f, lin(-10.f), 300.0); // 20 dB above threshold
    CHECK_THAT(lastGainDb(o, lin(-10.f)), WithinAbs(0.0, 0.5));
    CHECK_THAT(r.gr(), WithinAbs(0.0, 0.5));
}
TEST_CASE("gate: signal well below threshold is attenuated by range after hold+release, GR ~ range")
{
    Rig r;
    configure(r);
    r.feed(1000.f, lin(-10.f), 300.0);              // open
    auto o = r.feed(1000.f, lin(-50.f), 600.0);     // 20 dB below threshold; hold 50 + release 50 << 600
    CHECK_THAT(lastGainDb(o, lin(-50.f)), WithinAbs(-30.0, 1.0));
    CHECK_THAT(r.gr(), WithinAbs(30.0, 1.0));
}
TEST_CASE("gate: range is honoured (range 12 -> -12 dB, range 0 -> unity)")
{
    Rig r;
    configure(r);
    r.set("range", 12.f);
    closeGate(r);
    auto o = r.feed(1000.f, lin(-50.f), 300.0);
    CHECK_THAT(lastGainDb(o, lin(-50.f)), WithinAbs(-12.0, 1.0));
    CHECK_THAT(r.gr(), WithinAbs(12.0, 1.0));
    r.set("range", 0.f);
    o = r.feed(1000.f, lin(-50.f), 300.0);
    CHECK_THAT(lastGainDb(o, lin(-50.f)), WithinAbs(0.0, 0.5));
    CHECK_THAT(r.gr(), WithinAbs(0.0, 0.5));
}
TEST_CASE("gate: slow attack ramps up gradually, then reaches unity")
{
    Rig r;
    configure(r);
    r.set("attack", 50.f);
    closeGate(r);
    auto o = r.feed(1000.f, lin(-10.f), 600.0);
    CHECK(peak(o, 0, 2) < 0.7f * lin(-10.f));   // 2 ms into a 50 ms attack: nowhere near open
    CHECK_THAT(lastGainDb(o, lin(-10.f)), WithinAbs(0.0, 0.5));
}
TEST_CASE("gate: hysteresis - level between close and open thresholds keeps an open gate open")
{
    Rig r;
    configure(r); // open at -30, close at -34; test level -32
    r.feed(1000.f, lin(-10.f), 300.0);
    auto o = r.feed(1000.f, lin(-32.f), 600.0);
    CHECK_THAT(lastGainDb(o, lin(-32.f)), WithinAbs(0.0, 1.0));
    CHECK_THAT(r.gr(), WithinAbs(0.0, 1.0));
}
TEST_CASE("gate: hysteresis - same level does not open a closed gate")
{
    Rig r;
    configure(r);
    closeGate(r);
    auto o = r.feed(1000.f, lin(-32.f), 600.0);
    CHECK_THAT(lastGainDb(o, lin(-32.f)), WithinAbs(-30.0, 1.0));
    CHECK_THAT(r.gr(), WithinAbs(30.0, 1.0));
}
TEST_CASE("gate: hysteresis 0 - the same -32 dB level now closes an open gate")
{
    Rig r;
    configure(r);
    r.set("hysteresis", 0.f);
    r.feed(1000.f, lin(-10.f), 300.0);
    auto o = r.feed(1000.f, lin(-32.f), 600.0);
    CHECK_THAT(lastGainDb(o, lin(-32.f)), WithinAbs(-30.0, 1.0));
}
TEST_CASE("gate: hold keeps the gate open after the signal drops, then it closes")
{
    Rig r;
    configure(r);
    r.set("hold", 200.f);
    r.set("release", 50.f);
    r.feed(1000.f, lin(-10.f), 300.0);
    auto o = r.feed(1000.f, lin(-50.f), 800.0); // drop below close level at t=0
    auto gainAt = [&](double fromMs, double toMs) { return db(peak(o, fromMs, toMs) / lin(-50.f)); };
    CHECK_THAT(gainAt(100, 120), WithinAbs(0.0, 1.0));    // within hold: still open
    CHECK_THAT(gainAt(160, 180), WithinAbs(0.0, 1.0));    // still within 200 ms hold (detector decay slack)
    CHECK_THAT(gainAt(700, 800), WithinAbs(-30.0, 1.0));  // long after hold+release: closed
}
TEST_CASE("gate: hold 0 / release 5 closes quickly")
{
    Rig r;
    configure(r);
    r.set("hold", 0.f);
    r.set("release", 5.f);
    r.feed(1000.f, lin(-10.f), 300.0);
    auto o = r.feed(1000.f, lin(-50.f), 300.0);
    CHECK(db(peak(o, 100, 120) / lin(-50.f)) < -25.f);
}
TEST_CASE("gate: sidechain HPF - loud 30 Hz rumble does not open the gate, 1 kHz at the same level does")
{
    Rig r;
    configure(r);
    r.set("threshold", -20.f);
    r.set("hysteresis", 0.f);
    closeGate(r);
    const float a = lin(-10.f); // 10 dB above threshold, raw
    auto o = r.feed(30.f, a, 800.0);
    CHECK(db(peak(o, 700, 800) / a) < -25.f);      // still closed (-30 dB)
    CHECK_THAT(r.gr(), WithinAbs(30.0, 1.0));
    o = r.feed(1000.f, a, 400.0);
    CHECK_THAT(lastGainDb(o, a), WithinAbs(0.0, 0.5));
    CHECK_THAT(r.gr(), WithinAbs(0.0, 0.5));
}
TEST_CASE("gate: HPF only feeds the detector - open gate passes 30 Hz unfiltered")
{
    Rig r;
    configure(r);
    r.set("threshold", -20.f);
    r.feed(1000.f, lin(-10.f), 300.0); // open
    auto o = r.feed(30.f, lin(-10.f), 20.0);
    CHECK_THAT(db(peak(o, 0, 20) / lin(-10.f)), WithinAbs(0.0, 0.5)); // not filtered/attenuated in the audio path
}
TEST_CASE("gate: parameters set via apvts are picked up by processBlock")
{
    Rig r;
    configure(r);
    r.set("threshold", -50.f);
    r.feed(1000.f, lin(-40.f), 400.0);
    auto o = r.feed(1000.f, lin(-40.f), 300.0);
    CHECK_THAT(lastGainDb(o, lin(-40.f)), WithinAbs(0.0, 0.5)); // above -50: open
    r.set("threshold", -20.f);
    o = r.feed(1000.f, lin(-40.f), 600.0);
    CHECK_THAT(lastGainDb(o, lin(-40.f)), WithinAbs(-30.0, 1.0)); // now below: closed
    r.set("threshold", -50.f);
    o = r.feed(1000.f, lin(-40.f), 400.0);
    CHECK_THAT(lastGainDb(o, lin(-40.f)), WithinAbs(0.0, 0.5));
}
TEST_CASE("gate: defaults - -40 dB tone opens (threshold -50), -70 dB is attenuated by 40 dB")
{
    Rig r;
    auto o = r.feed(1000.f, lin(-40.f), 500.0);
    CHECK_THAT(lastGainDb(o, lin(-40.f)), WithinAbs(0.0, 0.5));
    o = r.feed(1000.f, lin(-70.f), 1000.0);
    CHECK_THAT(lastGainDb(o, lin(-70.f)), WithinAbs(-40.0, 1.0));
    CHECK_THAT(r.gr(), WithinAbs(40.0, 1.0));
}
TEST_CASE("gate: silence gives no NaN/denormals, then GR reports closed")
{
    Rig r;
    configure(r);
    r.feed(1000.f, lin(-10.f), 200.0);
    auto o = r.feed(1000.f, 0.f, 2000.0);
    for (float x : o)
    {
        REQUIRE(std::isfinite(x));
        REQUIRE(std::fpclassify(x) != FP_SUBNORMAL);
    }
    CHECK_THAT(r.gr(), WithinAbs(30.0, 1.0));
    CHECK(std::isfinite(r.gr()));
}
TEST_CASE("gate: no allocations in processBlock after prepare (incl. param changes)")
{
    Rig r;
    configure(r);
    r.feed(1000.f, lin(-10.f), 50.0); // warm-up
    juce::AudioBuffer<float> b(1, kBlock);
    juce::MidiBuffer m;
    for (int i = 0; i < kBlock; ++i) b.setSample(0, i, lin(-50.f) * (float) std::sin(0.13 * i));
    r.set("threshold", -20.f);
    r.set("release", 10.f);
    allochook::NoAlloc g;
    for (int k = 0; k < 1000; ++k) r.n.processBlock(b, m);
    CHECK(g.count() == 0);
    CHECK(r.gr() > 20.f); // actually gating (guards against stub passing vacuously)
}
TEST_CASE("gate: bypass passes signal untouched")
{
    Rig r;
    configure(r);
    closeGate(r);
    r.n.setBypassed(true);
    auto o = r.feed(1000.f, lin(-50.f), 100.0);
    CHECK_THAT(lastGainDb(o, lin(-50.f)), WithinAbs(0.0, 0.01));
    CHECK(r.n.apvts.getParameter("threshold") != nullptr); // fails on stub: params must exist
}
TEST_CASE("registry: builtIn creates gate with display name Noise Gate")
{
    auto& reg = NodeRegistry::builtIn();
    auto ids = reg.ids();
    CHECK(std::find(ids.begin(), ids.end(), juce::String("gate")) != ids.end());
    CHECK(reg.displayName("gate") == "Noise Gate");
    auto n = reg.create("gate");
    REQUIRE(n != nullptr);
    CHECK(n->getTypeId() == "gate");
    CHECK(n->getLatencySamples() == 0);
}
TEST_CASE("registerBuiltInNodes: registers gate into a fresh registry")
{
    NodeRegistry reg;
    registerBuiltInNodes(reg);
    CHECK(reg.create("gate") != nullptr);
    CHECK(reg.create("gain") != nullptr);
}
