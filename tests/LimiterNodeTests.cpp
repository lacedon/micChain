#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <random>
#include <vector>
#include "AllocHook.h"
#include "ChainHarness.h"
#include "engine/NodeRegistry.h"
#include "nodes/LimiterNode.h"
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
    LimiterNode n;
    Rig() { n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock); }

    void set(const char* id, float plain)
    {
        auto* p = n.apvts.getParameter(id);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(plain));
    }
    // lookahead is applied on prepare (documented in LimiterNode.h)
    void setLookahead(float ms) { set("lookahead", ms); n.prepareToPlay(kSr, kBlock); }
    std::vector<float> run(const std::vector<float>& in)
    {
        std::vector<float> out;
        juce::AudioBuffer<float> b(1, kBlock);
        juce::MidiBuffer m;
        for (size_t s = 0; s + kBlock <= in.size(); s += kBlock)
        {
            for (int i = 0; i < kBlock; ++i) b.setSample(0, i, in[s + (size_t) i]);
            n.processBlock(b, m);
            for (int i = 0; i < kBlock; ++i) out.push_back(b.getSample(0, i));
        }
        return out;
    }
    float gr() const { return n.gainReductionMeter.gainReduction.load(); }
};

std::vector<float> sine(float freq, float amp, double ms, double* ph = nullptr)
{
    std::vector<float> v((size_t) (ms * kSr / 1000.0) / kBlock * kBlock);
    for (size_t i = 0; i < v.size(); ++i) v[i] = amp * (float) std::sin(2.0 * kPi * freq * (double) i / kSr);
    (void) ph;
    return v;
}
std::vector<float> noise(float amp, double ms, unsigned seed)
{
    std::mt19937 g(seed);
    std::uniform_real_distribution<float> d(-1.f, 1.f);
    std::vector<float> v((size_t) (ms * kSr / 1000.0) / kBlock * kBlock);
    for (auto& x : v) x = amp * d(g);
    return v;
}
std::vector<float> impulses(float amp, double ms)
{
    std::vector<float> v((size_t) (ms * kSr / 1000.0) / kBlock * kBlock, 0.f);
    for (size_t i = 100; i < v.size(); i += 777) v[i] = (i / 777) % 2 ? amp : -amp;
    return v;
}
float maxAbs(const std::vector<float>& o, size_t from = 0)
{
    float p = 0.f;
    for (size_t i = from; i < o.size(); ++i) p = std::max(p, std::abs(o[i]));
    return p;
}
}

TEST_CASE("limiter: identity, typeId, params with ranges and defaults, latency 0")
{
    Rig r;
    CHECK(r.n.getTypeId() == "limiter");
    CHECK(r.n.getLatencySamples() == 0);
    struct P { const char* id; double lo, hi, def; };
    const P ps[] = { { "ceiling", -24, 0, -1 }, { "release", 1, 1000, 50 }, { "lookahead", 0, 3, 0 } };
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
TEST_CASE("limiter: signal well below ceiling (<= ceiling-12 dB) passes transparently")
{
    for (float ceil : { -1.f, -6.f, -12.f })
        for (float la : { 0.f, 3.f })
        {
            INFO("ceiling " << ceil << " lookahead " << la);
            Rig r;
            r.set("ceiling", ceil);
            r.setLookahead(la);
            const int lat = r.n.getLatencySamples();
            auto in = sine(1000.f, lin(ceil - 12.f), 300.0);
            auto out = r.run(in);
            // compare to input delayed by the reported latency
            float maxErr = 0.f;
            for (size_t i = (size_t) lat + 4800; i < out.size(); ++i) maxErr = std::max(maxErr, std::abs(out[i] - in[i - (size_t) lat]));
            CHECK(db(1.f + maxErr / lin(ceil - 12.f)) < 0.1f);
            CHECK(maxErr < 1e-3f * lin(ceil - 12.f));
            CHECK_THAT(r.gr(), WithinAbs(0.0, 0.05));
        }
}
TEST_CASE("limiter: sine at ceiling-3 dB passes unchanged (soft clip is only a safety net)")
{
    for (float la : { 0.f, 3.f })
    {
        Rig r;
        r.setLookahead(la);
        const int lat = r.n.getLatencySamples();
        auto in = sine(1000.f, lin(-1.f - 3.f), 300.0);
        auto out = r.run(in);
        float maxErr = 0.f;
        for (size_t i = (size_t) lat + 4800; i < out.size(); ++i) maxErr = std::max(maxErr, std::abs(out[i] - in[i - (size_t) lat]));
        CHECK(db(1.f + maxErr / lin(-4.f)) < 0.01f);
        CHECK_THAT(r.gr(), WithinAbs(0.0, 0.01));
    }
}
TEST_CASE("limiter: +20 dB peaks never exceed ceiling (sine, noise, impulses; lookahead 0 and 3 ms)")
{
    for (float ceil : { 0.f, -1.f, -6.f, -18.f, -24.f })
        for (float la : { 0.f, 3.f })
        {
            INFO("ceiling " << ceil << " lookahead " << la);
            const float limit = lin(ceil);
            Rig r;
            r.set("ceiling", ceil);
            r.setLookahead(la);
            const float over = lin(ceil + 20.f);
            auto o1 = r.run(sine(1000.f, over, 300.0));
            CHECK(maxAbs(o1) <= limit);
            auto o2 = r.run(noise(over, 300.0, 42));
            CHECK(maxAbs(o2) <= limit);
            auto o3 = r.run(impulses(over, 300.0));
            CHECK(maxAbs(o3) <= limit);
            // sudden onset of an extreme step right after silence
            std::vector<float> step(kBlock * 4, 0.f);
            for (size_t i = kBlock; i < step.size(); ++i) step[i] = 100.f;
            CHECK(maxAbs(r.run(step)) <= limit);
            CHECK(maxAbs(o1, 4800) > 0.5f * limit); // limiting, not muting
        }
}
TEST_CASE("limiter: release - gain recovers toward unity over ~release time")
{
    auto grAfter = [](float releaseMs, double afterMs)
    {
        Rig r;
        r.set("ceiling", -1.f);
        r.set("release", releaseMs);
        r.run(sine(1000.f, lin(19.f), 200.0));   // +20 dB over ceiling
        r.run(sine(1000.f, lin(-40.f), afterMs)); // quiet, well below ceiling
        return r.gr();
    };
    CHECK(grAfter(50.f, 5.0) > 3.f);                // not instant
    CHECK(grAfter(50.f, 300.0) < 0.5f);             // 6 time constants: recovered
    CHECK(grAfter(500.f, 100.0) > grAfter(20.f, 100.0) + 3.f); // longer release recovers slower
    CHECK(grAfter(1000.f, 20.0) > 3.f);
}
TEST_CASE("limiter: recovered output returns to unity gain")
{
    Rig r;
    r.set("release", 20.f);
    CHECK(maxAbs(r.run(sine(1000.f, lin(19.f), 200.0))) <= lin(-1.f)); // really limited first
    auto in = sine(1000.f, lin(-40.f), 500.0);
    auto o = r.run(in);
    CHECK(db(maxAbs(o, o.size() - 4800) / maxAbs(in, in.size() - 4800)) > -0.1f);
}
TEST_CASE("limiter: latency 0 by default, round(lookahead*sr) after prepare")
{
    Rig r;
    CHECK(r.n.getLatencySamples() == 0);
    r.setLookahead(1.f);
    CHECK(r.n.getLatencySamples() == 48);
    r.setLookahead(3.f);
    CHECK(r.n.getLatencySamples() == 144);
    r.setLookahead(0.f);
    CHECK(r.n.getLatencySamples() == 0);
    r.set("lookahead", 1.f);
    r.n.prepareToPlay(44100.0, kBlock);
    CHECK(r.n.getLatencySamples() == 44); // round(44.1)
}
TEST_CASE("limiter: lookahead path delays signal by exactly the reported latency")
{
    for (float la : { 1.f, 3.f })
    {
        Rig r;
        r.setLookahead(la);
        const size_t lat = (size_t) r.n.getLatencySamples();
        REQUIRE(lat > 0);
        std::vector<float> in(kBlock * 20, 0.f);
        in[500] = 0.1f; // -20 dB, below ceiling -1
        auto o = r.run(in);
        size_t at = 0;
        for (size_t i = 0; i < o.size(); ++i) if (std::abs(o[i]) > 0.05f) { at = i; break; }
        CHECK(at == 500 + lat);
        CHECK_THAT(o[500 + lat], WithinAbs(0.1, 1e-4));
        CHECK(maxAbs(o) < 0.1001f);
    }
}
TEST_CASE("limiter: lookahead reduces gain before the peak arrives")
{
    Rig r;
    r.set("ceiling", -6.f);
    r.setLookahead(3.f);
    const size_t lat = (size_t) r.n.getLatencySamples();
    std::vector<float> in(kBlock * 20, 0.05f);
    for (size_t i = 480; i < in.size(); ++i) in[i] = 1.f; // step well above ceiling
    auto o = r.run(in);
    // the pre-step low signal is attenuated ahead of the step (gain computed from lookahead window)
    CHECK(o[480 + lat - 1] < 0.05f * 0.99f);
    CHECK(maxAbs(o) <= lin(-6.f));
}
TEST_CASE("limiter: GR meter > 0 under overload, ~0 when idle")
{
    Rig r;
    r.set("ceiling", -6.f);
    CHECK_THAT(r.gr(), WithinAbs(0.0, 1e-6));
    r.run(sine(1000.f, lin(-6.f + 12.f), 200.0));
    CHECK(r.gr() > 6.f);
    CHECK(std::isfinite(r.gr()));
    Rig q;
    q.run(sine(1000.f, lin(-40.f), 200.0));
    CHECK_THAT(q.gr(), WithinAbs(0.0, 0.05));
}
TEST_CASE("limiter: ceiling changes apply live via apvts")
{
    Rig r;
    r.set("ceiling", -3.f);
    r.n.prepareToPlay(kSr, kBlock); // the first ceiling applies at once
    CHECK(maxAbs(r.run(sine(1000.f, 2.f, 200.0))) <= lin(-3.f));
    r.set("ceiling", -12.f);
    auto o = r.run(sine(1000.f, 2.f, 200.0));
    // It moves there in a straight line over 20 ms (960 samples), and no sample is above it on the way.
    for (size_t i = 0; i < o.size(); ++i)
        REQUIRE(std::abs(o[i]) <= std::max(lin(-12.f), lin(-3.f) + (lin(-12.f) - lin(-3.f)) * (float) (i + 1) / 960.f + 1e-5f));
    CHECK(maxAbs(o, 960) <= lin(-12.f));
    CHECK(maxAbs(o, 4800) > 0.5f * lin(-12.f));
}
TEST_CASE("limiter: changing the ceiling makes no step")
{
    for (double lookahead : { 0.0, 3.0 })
        for (int moves : { 1, 30 })
        {
            auto c = test::chainOf(std::make_unique<LimiterNode>());
            test::set(*c->node(0), "lookahead", lookahead);
            c->prepare(test::kSr, test::kBlock);
            INFO("lookahead " << lookahead << ", " << moves << " moves");
            CHECK(test::worstStep(*c, [&](double t) { test::set(*c->node(0), "ceiling", -24.0 * t); }, moves) <= 1.3f);
        }
}
TEST_CASE("limiter: the ceiling takes 20 ms at every sample rate")
{
    for (double sr : { 44100.0, 192000.0 })
    {
        LimiterNode n;
        test::set(n, "ceiling", 0);
        n.prepare(sr, 1);
        juce::AudioBuffer<float> b(1, 1); juce::MidiBuffer m;
        auto next = [&] { b.setSample(0, 0, 4.f); n.processBlock(b, m); return b.getSample(0, 0); };
        for (int i = 0; i < 100; ++i) next();
        test::set(n, "ceiling", -24);
        const int length = (int) (0.02 * sr);
        float last = 0.f;
        for (int i = 1; i < length; ++i) last = next();
        INFO(sr << " Hz");
        const float end = next();
        CHECK(end <= lin(-24.f));
        CHECK(last > end * 1.001f);
        CHECK(next() == end);
    }
}
TEST_CASE("limiter: the ceiling applies from the first sample after prepare and reset")
{
    Rig r;
    for (bool prepare : { true, false })
    {
        r.set("ceiling", 0.f);
        r.run(sine(1000.f, 2.f, 200.0));
        r.set("ceiling", -12.f);
        if (prepare) r.n.prepareToPlay(kSr, kBlock); else r.n.reset();
        CHECK(maxAbs(r.run(sine(1000.f, 2.f, 200.0))) <= lin(-12.f));
    }
}
TEST_CASE("limiter: silence gives no NaN/denormals, GR returns to 0")
{
    for (float la : { 0.f, 3.f })
    {
        Rig r;
        r.setLookahead(la);
        r.run(sine(1000.f, lin(10.f), 200.0));
        auto o = r.run(std::vector<float>((size_t) (3000.0 * kSr / 1000.0) / kBlock * kBlock, 0.f));
        for (float x : o)
        {
            REQUIRE(std::isfinite(x));
            REQUIRE(std::fpclassify(x) != FP_SUBNORMAL);
        }
        CHECK_THAT(r.gr(), WithinAbs(0.0, 0.05));
    }
}
TEST_CASE("limiter: no allocations in processBlock after prepare (incl. param changes, lookahead)")
{
    for (float la : { 0.f, 3.f })
    {
        Rig r;
        r.setLookahead(la);
        juce::AudioBuffer<float> b(1, kBlock);
        juce::MidiBuffer m;
        auto fill = [&] { for (int i = 0; i < kBlock; ++i) b.setSample(0, i, 4.f * (float) std::sin(0.13 * i)); };
        allochook::NoAlloc g;
        for (int k = 0; k < 300; ++k) fill(), r.n.processBlock(b, m);
        r.set("ceiling", -12.f);
        r.set("release", 5.f);
        for (int k = 0; k < 300; ++k) fill(), r.n.processBlock(b, m);
        CHECK(g.count() == 0);
        CHECK(r.gr() > 5.f);
    }
}
TEST_CASE("registry: builtIn creates limiter with display name Limiter")
{
    auto& reg = NodeRegistry::builtIn();
    auto ids = reg.ids();
    CHECK(std::find(ids.begin(), ids.end(), juce::String("limiter")) != ids.end());
    CHECK(reg.displayName("limiter") == "Limiter");
    auto n = reg.create("limiter");
    REQUIRE(n != nullptr);
    CHECK(n->getTypeId() == "limiter");
    CHECK(n->getLatencySamples() == 0);
}
TEST_CASE("limiter: bypassed with lookahead passes audio with zero delay")
{
    Rig r;
    r.setLookahead(3.f);
    REQUIRE(r.n.getLatencySamples() > 0);
    r.n.setBypassed(true);
    std::vector<float> in(kBlock * 20, 0.f);
    in[500] = 0.1f;
    auto o = r.run(in);
    CHECK(o[500] == 0.1f);
}

TEST_CASE("limiter: after a bypass the old gain reduction is forgotten")
{
    Rig r;
    r.run(sine(1000.f, 2.f, 100));
    REQUIRE(r.gr() > 6.f);
    r.n.setBypassed(true);
    r.run(sine(1000.f, 0.1f, 1));
    r.n.setBypassed(false);
    const auto quiet = sine(1000.f, 0.1f, 10);
    CHECK(r.run(quiet) == quiet);
}
