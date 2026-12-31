#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <vector>
#include "AllocHook.h"
#include "ChainHarness.h"
#include "engine/NodeRegistry.h"
#include "nodes/EqNode.h"
using namespace micchain;
using Catch::Matchers::WithinAbs;
using Bt = EqNode::BandType;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBlock = 64;
constexpr double kPi = 3.14159265358979323846;

struct Rig
{
    EqNode n;
    double phase = 0.0;
    Rig() { n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock); }
    void set(const char* id, float plain)
    {
        auto* p = n.apvts.getParameter(id);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(plain));
    }
    // Feeds a sine for ms; returns output.
    std::vector<float> feed(double freq, float amp, double ms)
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
    // Steady-state gain in dB at freq: settle, then RMS ratio over the last 200 ms (sine RMS = amp/sqrt2)
    double gainDb(double freq)
    {
        const float amp = 0.1f;
        feed(freq, amp, 500.0); // settle (20 Hz low-cut needs time)
        auto o = feed(freq, amp, 200.0);
        double s = 0;
        for (float x : o) s += (double) x * x;
        const double rms = std::sqrt(s / (double) o.size());
        return 20.0 * std::log10(rms / (amp / std::sqrt(2.0)));
    }
};
}

TEST_CASE("eq: defaults are flat - null test within 1e-5")
{
    Rig r;
    juce::AudioBuffer<float> b(1, kBlock), ref(1, kBlock);
    juce::MidiBuffer m;
    juce::Random rnd(7);
    float worst = 0.f;
    for (int k = 0; k < 200; ++k)
    {
        for (int i = 0; i < kBlock; ++i) b.setSample(0, i, rnd.nextFloat() * 1.6f - 0.8f);
        ref.makeCopyOf(b);
        r.n.processBlock(b, m);
        for (int i = 0; i < kBlock; ++i) worst = std::max(worst, std::abs(b.getSample(0, i) - ref.getSample(0, i)));
    }
    CHECK(worst < 1e-5f);
}
TEST_CASE("eq: parameter ids, ranges and defaults")
{
    Rig r;
    auto range = [&](const char* id) -> const juce::NormalisableRange<float>& {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(r.n.apvts.getParameter(id));
        REQUIRE(p != nullptr);
        return p->getNormalisableRange();
    };
    auto def = [&](const char* id) { return r.n.apvts.getParameter(id)->convertFrom0to1(r.n.apvts.getParameter(id)->getDefaultValue()); };
    for (int i = 1; i <= 6; ++i)
    {
        const auto n = juce::String(i);
        for (auto s : { "_on", "_freq", "_q" }) CHECK(r.n.apvts.getParameter("b" + n + s) != nullptr);
        CHECK(range(("b" + n + "_q").toRawUTF8()).start == 0.1f);
        CHECK(range(("b" + n + "_q").toRawUTF8()).end == 10.f);
        if (i > 1)
        {
            CHECK(range(("b" + n + "_gain").toRawUTF8()).start == -18.f);
            CHECK(range(("b" + n + "_gain").toRawUTF8()).end == 18.f);
            CHECK(def(("b" + n + "_gain").toRawUTF8()) == 0.f);
            CHECK(def(("b" + n + "_on").toRawUTF8()) == 1.f);
        }
    }
    CHECK(r.n.apvts.getParameter("b1_gain") == nullptr); // low cut has no gain
    CHECK(range("b1_freq").start == 20.f);
    CHECK(range("b1_freq").end == 500.f);
    CHECK_THAT(def("b1_freq"), WithinAbs(80.0, 0.01));
    CHECK(def("b1_on") == 0.f);
}
TEST_CASE("eq: bell +6 dB at 1 kHz Q 1 measures +6 dB on a sine")
{
    Rig r;
    r.set("b4_freq", 1000.f); r.set("b4_q", 1.f); r.set("b4_gain", 6.f);
    CHECK_THAT(r.gainDb(1000.0), WithinAbs(6.0, 0.2));
}
TEST_CASE("eq: magnitudeDb of bell +6 dB at 1 kHz Q 1 is +6 at centre, ~0 far away")
{
    auto s = EqNode::defaultSpecs();
    s[3] = { Bt::Bell, 1000, 6, 1, true };
    CHECK_THAT(EqNode::magnitudeDb(s, 1000.0, kSr), WithinAbs(6.0, 0.05));
    CHECK_THAT(EqNode::magnitudeDb(s, 30.0, kSr), WithinAbs(0.0, 0.3));
    CHECK_THAT(EqNode::magnitudeDb(s, 20000.0, kSr), WithinAbs(0.0, 0.5));
}
TEST_CASE("eq: default specs are flat (magnitudeDb == 0 everywhere)")
{
    auto s = EqNode::defaultSpecs();
    for (double f : { 20.0, 80.0, 500.0, 1000.0, 10000.0 }) CHECK_THAT(EqNode::magnitudeDb(s, f, kSr), WithinAbs(0.0, 1e-6));
}
TEST_CASE("eq: makeCoeffs of flat/off bands is identity; bell +6 dB is not")
{
    auto id = EqNode::makeCoeffs({ Bt::Bell, 1000, 0, 1, true }, kSr);
    CHECK_THAT(id.b0, WithinAbs(1.0, 1e-9)); CHECK_THAT(id.b1 - id.a1, WithinAbs(0.0, 1e-9));
    CHECK_THAT(id.b2 - id.a2, WithinAbs(0.0, 1e-9));
    auto off = EqNode::makeCoeffs({ Bt::Bell, 1000, 12, 1, false }, kSr);
    CHECK(off.b0 == 1.0); CHECK(off.b1 == 0.0); CHECK(off.b2 == 0.0); CHECK(off.a1 == 0.0); CHECK(off.a2 == 0.0);
    CHECK(std::abs(EqNode::makeCoeffs({ Bt::Bell, 1000, 6, 1, true }, kSr).b0 - 1.0) > 0.01);
}
TEST_CASE("eq: processing matches magnitudeDb at 100 Hz, 1 kHz, 5 kHz (several bands active)")
{
    Rig r;
    auto s = EqNode::defaultSpecs();
    r.set("b1_on", 1.f); s[0].on = true; // low cut at 80
    r.set("b2_gain", 4.f); s[1].gainDb = 4;
    r.set("b4_gain", 6.f); s[3].gainDb = 6;
    r.set("b5_gain", -5.f); s[4].gainDb = -5;
    r.set("b6_gain", -7.f); s[5].gainDb = -7;
    CHECK(EqNode::magnitudeDb(s, 1000.0, kSr) > 4.0); // not vacuous
    for (double f : { 100.0, 1000.0, 5000.0 })
        CHECK_THAT(r.gainDb(f), WithinAbs(EqNode::magnitudeDb(s, f, kSr), 0.3));
}
TEST_CASE("eq: low shelf gain far below corner ~ gain, ~0 far above")
{
    Rig r;
    r.set("b2_freq", 500.f); r.set("b2_gain", 9.f);
    CHECK_THAT(r.gainDb(40.0), WithinAbs(9.0, 0.5));
    CHECK_THAT(r.gainDb(10000.0), WithinAbs(0.0, 0.3));
    auto s = EqNode::defaultSpecs();
    s[1] = { Bt::LowShelf, 500, 9, 0.707, true };
    CHECK_THAT(EqNode::magnitudeDb(s, 30.0, kSr), WithinAbs(9.0, 0.3));
    CHECK_THAT(EqNode::magnitudeDb(s, 15000.0, kSr), WithinAbs(0.0, 0.3));
}
TEST_CASE("eq: high shelf gain far above corner ~ gain, ~0 far below")
{
    Rig r;
    r.set("b6_freq", 3000.f); r.set("b6_gain", -9.f);
    CHECK_THAT(r.gainDb(15000.0), WithinAbs(-9.0, 0.7));
    CHECK_THAT(r.gainDb(100.0), WithinAbs(0.0, 0.3));
    auto s = EqNode::defaultSpecs();
    s[5] = { Bt::HighShelf, 3000, -9, 0.707, true };
    CHECK_THAT(EqNode::magnitudeDb(s, 20000.0, kSr), WithinAbs(-9.0, 1.0));
    CHECK_THAT(EqNode::magnitudeDb(s, 50.0, kSr), WithinAbs(0.0, 0.3));
}
TEST_CASE("eq: low cut at 80 Hz Q 0.707 is -3 dB at corner, >= 20 dB down at 20 Hz, flat well above")
{
    Rig r;
    r.set("b1_on", 1.f); r.set("b1_freq", 80.f); r.set("b1_q", 0.707f);
    CHECK_THAT(r.gainDb(80.0), WithinAbs(-3.0, 0.3));
    CHECK(r.gainDb(20.0) < -20.0);
    CHECK_THAT(r.gainDb(1000.0), WithinAbs(0.0, 0.2));
    auto s = EqNode::defaultSpecs();
    s[0].on = true;
    CHECK_THAT(EqNode::magnitudeDb(s, 80.0, kSr), WithinAbs(-3.0, 0.1));
    CHECK(EqNode::magnitudeDb(s, 20.0, kSr) < -20.0);
}
TEST_CASE("eq: band off has no effect (processing and magnitudeDb)")
{
    Rig r;
    r.set("b4_gain", 12.f);
    CHECK(r.gainDb(1000.0) > 11.0); // enabled first: proves the band does something
    r.set("b4_on", 0.f);
    CHECK_THAT(r.gainDb(1000.0), WithinAbs(0.0, 0.05));
    auto s = EqNode::defaultSpecs();
    s[3].gainDb = 12; s[3].on = false;
    CHECK_THAT(EqNode::magnitudeDb(s, 1000.0, kSr), WithinAbs(0.0, 1e-9));
}
TEST_CASE("eq: parameter changes are picked up between blocks")
{
    Rig r;
    CHECK_THAT(r.gainDb(1000.0), WithinAbs(0.0, 0.05));
    r.set("b4_gain", 10.f);
    CHECK_THAT(r.gainDb(1000.0), WithinAbs(10.0, 0.2));
    r.set("b4_gain", -10.f);
    CHECK_THAT(r.gainDb(1000.0), WithinAbs(-10.0, 0.2));
    r.set("b4_freq", 4000.f);
    CHECK_THAT(r.gainDb(4000.0), WithinAbs(-10.0, 0.2));
    CHECK_THAT(r.gainDb(1000.0), WithinAbs(0.0, 1.5));
}
TEST_CASE("eq: changing a band makes no step")
{
    struct Change { const char* id; double from, to; std::vector<std::pair<const char*, double>> others; };
    const Change changes[] = {
        { "b3_gain", 0, 18, {} }, { "b3_freq", 200, 2000, { { "b3_gain", 12 } } }, { "b3_q", 0.3, 10, { { "b3_gain", 12 } } },
        { "b3_freq", 20, 20000, { { "b3_gain", 18 }, { "b3_q", 10 } } }, { "b3_on", 0, 1, { { "b3_gain", 12 } } },
        { "b1_on", 0, 1, { { "b1_freq", 200 } } }, { "b1_freq", 20, 500, { { "b1_on", 1 } } }, { "b1_q", 0.3, 5, { { "b1_on", 1 }, { "b1_freq", 200 } } },
        { "b2_gain", -18, 18, { { "b2_freq", 200 } } }, { "b2_freq", 50, 2000, { { "b2_gain", 12 } } }, { "b2_on", 0, 1, { { "b2_gain", 12 } } },
        { "b6_gain", -18, 18, { { "b6_freq", 200 } } }, { "b6_freq", 50, 2000, { { "b6_gain", 12 } } }, { "b6_on", 0, 1, { { "b6_gain", 12 }, { "b6_freq", 200 } } },
    };
    for (auto& ch : changes)
        for (int moves : { 1, 30 })
        {
            const bool isSwitch = juce::String(ch.id).endsWith("_on"), passesTone = ch.others.size() == 2 && ch.to == 20000;
            if (moves > 1 && (isSwitch || passesTone)) continue; // the last one is really louder on the way, at the tone
            auto c = test::chainOf(std::make_unique<EqNode>());
            auto& n = *c->node(0);
            for (auto [id, v] : ch.others) test::set(n, id, v);
            c->prepare(test::kSr, test::kBlock);
            INFO(ch.id << " " << ch.from << " - " << ch.to << " in " << moves << " moves");
            CHECK(test::worstStep(*c, [&](double t) { test::set(n, ch.id, ch.from + (ch.to - ch.from) * t); }, moves) <= 1.3f);
        }
}
// A narrow, low filter needs longer than a crossfade to build up: it must not start again at every small change.
TEST_CASE("eq: a small change or a drag keeps the level of a narrow band")
{
    struct Band { const char* prefix; double hz, gain, q; };
    const Band bands[] = { { "b3_", 50, -18, 10 }, { "b3_", 100, 18, 10 }, { "b3_", 50, -18, 1 }, { "b1_", 100, 0, 10 } };
    struct Nudge { const char* id; double by; };
    for (auto& band : bands)
        for (auto [sr, block] : { std::pair { 48000.0, 64 }, { 44100.0, 512 }, { 192000.0, 32 } })
            for (auto [id, by] : { Nudge { "gain", 0.1 }, { "gain", 2.5 }, { "gain", 11.5 }, { "freq", 0.004 * band.hz }, { "q", -0.05 * band.q }, { "q", -0.4 * band.q } })
            {
                if (juce::String(id) == "gain" && band.gain == 0) continue;
                auto c = test::chainOf(std::make_unique<EqNode>());
                auto& n = *c->node(0);
                auto param = [&](const char* name) { return juce::String(band.prefix) + name; };
                if (band.gain == 0) test::set(n, "b1_on", 1); else test::set(n, param("gain"), band.gain);
                test::set(n, param("freq"), band.hz);
                test::set(n, param("q"), band.q);
                c->prepare(sr, block);
                test::Tone t { *c, sr, block, band.hz };
                const int period = (int) std::ceil(sr / band.hz);
                auto level = [&](int samples) { const auto from = t.out.size(); t.run(samples); return test::peakDb(t.out, from); };
                t.run((int) sr);
                const float before = level(period);
                const double at = juce::String(id) == "gain" ? band.gain : juce::String(id) == "freq" ? band.hz : band.q;
                const double sign = at > 0 && juce::String(id) == "gain" ? -1 : 1;
                std::vector<float> levels;
                auto measure = [&] { for (int i = 0; i < 25; ++i) levels.push_back(level(period)); };
                INFO(band.prefix << " " << band.hz << " Hz, " << band.gain << " dB, Q " << band.q << ": " << id << " by " << by << " at " << sr);
                test::set(n, param(id), at + sign * by);
                measure();
                t.run((int) sr);
                const float after = level(period);
                for (float l : levels) { REQUIRE(l <= std::max(before, after) + 1.f); REQUIRE(l >= std::min(before, after) - 1.f); }
                // The same way back in a drag of 2 s
                levels.clear();
                for (int k = 1; k <= 100; ++k)
                {
                    test::set(n, param(id), at + sign * by * (1.0 - k / 100.0));
                    levels.push_back(level(std::max(period, (int) (0.02 * sr))));
                }
                for (float l : levels) { REQUIRE(l <= std::max(before, after) + 1.f); REQUIRE(l >= std::min(before, after) - 1.f); }
            }
}
TEST_CASE("eq: a small change is up to 1.25x in frequency, 2x in Q and 12 dB")
{
    struct Limit { const char* id; double from, inside, outside; };
    for (auto [id, from, inside, outside] : { Limit { "b3_freq", 100, 124, 126 }, { "b3_freq", 100, 81, 79 },
                                              { "b3_q", 4, 7.9, 8.1 }, { "b3_q", 4, 2.05, 1.95 },
                                              { "b3_gain", 3, 14.9, 15.1 }, { "b3_gain", 3, -8.9, -9.1 } })
        for (double to : { inside, outside })
        {
            Rig r;
            r.set("b3_freq", 100); r.set("b3_q", 4); r.set("b3_gain", 3);
            r.feed(100.0, 0.5f, 500.0);
            r.set(id, (float) to);
            r.feed(100.0, 0.f, 24.0); // the old filter fades out; in silence only a filter that kept its memory still rings
            const auto rest = r.feed(100.0, 0.f, 4.0);
            INFO(id << " " << from << " -> " << to);
            CHECK(std::any_of(rest.begin(), rest.end(), [](float x) { return std::abs(x) > 1e-6f; }) == (to == inside)); // less: rounding in the flat bands
        }
}
TEST_CASE("eq: a narrow notch that sweeps over a hum takes it away")
{
    auto c = test::chainOf(std::make_unique<EqNode>());
    auto& n = *c->node(0);
    test::set(n, "b3_gain", -18); test::set(n, "b3_q", 10); test::set(n, "b3_freq", 40);
    c->prepare(test::kSr, test::kBlock);
    test::Tone t { *c, test::kSr, test::kBlock, 50 };
    t.run(48000);
    float lowest = 0.f;
    for (int k = 1; k <= 100; ++k) // 40 to 65 Hz in 2 s
    {
        test::set(n, "b3_freq", 40.0 * std::pow(65.0 / 40.0, k / 100.0));
        const auto from = t.out.size();
        t.run(960);
        lowest = std::min(lowest, test::peakDb(t.out, from));
    }
    CHECK(lowest <= -20.f - 17.f); // the tone is at -20 dB
}
TEST_CASE("eq: a gain change from end to end hardly peaks")
{
    for (double hz : { 25.0, 50.0, 100.0, 120.0, 200.0 })
        for (int up : { 0, 1 })
            for (int phase = 0; phase < 16; ++phase)
            {
                auto c = test::chainOf(std::make_unique<EqNode>());
                auto& n = *c->node(0);
                test::set(n, "b3_freq", 50); test::set(n, "b3_q", 10); test::set(n, "b3_gain", up ? -18 : 18);
                c->prepare(test::kSr, test::kBlock);
                test::Tone t { *c, test::kSr, test::kBlock, hz };
                auto peak = [&](int samples) { const auto from = t.out.size(); t.run(samples); return test::peakDb(t.out, from); };
                t.run(48000 + phase * (int) (test::kSr / hz / 16));
                const float before = peak(1920);
                test::set(n, "b3_gain", up ? 18 : -18);
                const float at = peak(48000), after = peak(1920);
                INFO(hz << " Hz, " << (up ? "up" : "down") << ", phase " << phase);
                REQUIRE(at <= std::max({ before, after, -20.f }) + 2.f);
            }
}
TEST_CASE("eq: a frequency change does not peak")
{
    auto c = test::chainOf(std::make_unique<EqNode>());
    auto& n = *c->node(0);
    test::set(n, "b3_gain", 18); test::set(n, "b3_q", 10); test::set(n, "b3_freq", 20000);
    c->prepare(test::kSr, test::kBlock);
    test::Tone t { *c };
    auto peak = [&](int samples) { const auto from = t.out.size(); t.run(samples); float p = 0.f; for (size_t i = from; i < t.out.size(); ++i) p = std::max(p, std::abs(t.out[i])); return p; };
    peak(48000);
    float before = peak(4800);
    for (float freq : { 20.f, 20000.f, 20.f, 20000.f })
    {
        t.run(37);
        test::set(n, "b3_freq", freq);
        const float at = peak(48000), after = peak(4800);
        INFO("to " << freq << " Hz");
        CHECK(20.f * std::log10(at / std::max(before, after)) <= 1.f);
        before = after;
    }
}
TEST_CASE("eq: the last of many changes is reached")
{
    auto dragged = test::chainOf(std::make_unique<EqNode>()), fresh = test::chainOf(std::make_unique<EqNode>());
    for (auto* c : { dragged.get(), fresh.get() }) test::set(*c->node(0), "b3_gain", 12);
    test::set(*fresh->node(0), "b3_freq", 300);
    for (auto* c : { dragged.get(), fresh.get() }) c->prepare(test::kSr, test::kBlock);
    test::Tone a { *dragged }, b { *fresh };
    for (int k = 1; k <= 100; ++k) { test::set(*dragged->node(0), "b3_freq", 2000 - 17 * k); a.run(64); b.run(64); }
    a.run(1920 + 64); b.run(1920 + 64); // two crossfades of 20 ms: the one that was running and the last one
    const auto from = a.out.size();
    a.run(4800); b.run(4800);
    float diff = 0.f;
    for (size_t i = from; i < a.out.size(); ++i) diff = std::max(diff, std::abs(a.out[i] - b.out[i]));
    CHECK(diff < 1e-3f);
}
TEST_CASE("eq: settings apply from the first sample after prepare and reset")
{
    auto used = test::chainOf(std::make_unique<EqNode>()), fresh = test::chainOf(std::make_unique<EqNode>());
    test::set(*fresh->node(0), "b3_gain", -6); test::set(*fresh->node(0), "b1_on", 1);
    fresh->prepare(test::kSr, test::kBlock);
    test::Tone want { *fresh };
    want.run(4800);
    auto& n = *used->node(0);
    used->prepare(test::kSr, test::kBlock);
    for (bool prepare : { true, false })
    {
        test::set(n, "b3_gain", 18); test::set(n, "b1_on", 0);
        test::Tone { *used }.run(4800);
        test::set(n, "b3_gain", 0); // the crossfade to this one is still running at the end
        test::Tone { *used }.run(100);
        test::set(n, "b3_gain", -6); test::set(n, "b1_on", 1);
        if (prepare) used->prepare(test::kSr, test::kBlock); else n.reset();
        test::Tone t { *used };
        t.run(4800);
        CHECK(t.out == want.out);
    }
    // Both could be in a crossfade: the first sample tells, because a filter without a past gives b0 times it.
    auto spec = EqNode::defaultSpecs()[2];
    spec.gainDb = 18;
    test::set(n, "b1_on", 0); test::set(n, "b3_gain", 18);
    for (bool prepare : { true, false })
    {
        test::Tone { *used }.run(4800);
        if (prepare) used->prepare(test::kSr, test::kBlock); else n.reset();
        float x = 0.1f;
        used->process(&x, 1);
        CHECK_THAT(x, WithinAbs(0.1 * EqNode::makeCoeffs(spec, test::kSr).b0, 1e-7));
    }
}
TEST_CASE("eq: a changed band takes 20 ms at every sample rate")
{
    for (double sr : { 44100.0, 192000.0 })
    {
        auto c = test::chainOf(std::make_unique<EqNode>());
        auto& n = *c->node(0);
        test::set(n, "b3_gain", 18);
        c->prepare(sr, 1);
        auto next = [&] { float x = 0.1f; c->process(&x, 1); return x; };
        for (int i = 0; i < (int) sr; ++i) next(); // a bell passes a constant signal as it is
        test::set(n, "b3_on", 0);
        test::set(n, "b3_gain", 0);
        // The band that is off gives exactly its input, so only the old filter's share of a sudden change is left.
        const int length = (int) (0.02 * sr);
        for (int i = 0; i < length - 20; ++i) next();
        float x = -0.1f;
        c->process(&x, 1);
        INFO(sr << " Hz");
        CHECK(x != -0.1f);
        for (int i = 0; i < 20; ++i) next();
        x = -0.1f;
        c->process(&x, 1);
        CHECK(x == -0.1f);
    }
}
TEST_CASE("eq: no allocations in processBlock after prepare (incl. param changes)")
{
    Rig r;
    r.set("b1_on", 1.f); r.set("b4_gain", 6.f);
    juce::AudioBuffer<float> b(1, kBlock);
    juce::MidiBuffer m;
    auto fill = [&] { for (int i = 0; i < kBlock; ++i) b.setSample(0, i, 0.5f * (float) std::sin(0.13 * i)); };
    float sum = 0.f;
    allochook::NoAlloc g;
    for (int k = 0; k < 200; ++k) fill(), r.n.processBlock(b, m);
    r.set("b4_gain", -6.f); r.set("b5_freq", 2500.f); r.set("b2_gain", 3.f);
    for (int k = 0; k < 200; ++k) fill(), r.n.processBlock(b, m), sum += std::abs(b.getSample(0, 5));
    CHECK(g.count() == 0);
    CHECK(sum > 0.f);
    // guards against the stub passing vacuously: EQ must actually change the signal
    fill();
    auto before = b.getSample(0, 20);
    r.n.processBlock(b, m);
    CHECK(std::abs(b.getSample(0, 20) - before) > 1e-3f);
}
TEST_CASE("eq: silence in -> silence out, no NaN/denormals, also after boost")
{
    Rig r;
    r.set("b1_on", 1.f); r.set("b4_gain", 18.f); r.set("b2_gain", 18.f);
    r.feed(1000.0, 0.5f, 100.0);
    auto o = r.feed(1000.0, 0.f, 3000.0);
    for (float x : o) { REQUIRE(std::isfinite(x)); REQUIRE(std::fpclassify(x) != FP_SUBNORMAL); }
    CHECK(std::abs(o.back()) < 1e-9f);
    // the signal before silence must actually have been boosted (guards vacuous pass)
    Rig r2;
    r2.set("b4_gain", 18.f);
    CHECK(r2.gainDb(1000.0) > 17.0);
}
TEST_CASE("registry: builtIn creates eq with display name EQ, latency 0")
{
    auto& reg = NodeRegistry::builtIn();
    auto ids = reg.ids();
    CHECK(std::find(ids.begin(), ids.end(), juce::String("eq")) != ids.end());
    CHECK(reg.displayName("eq") == "EQ");
    auto n = reg.create("eq");
    REQUIRE(n != nullptr);
    CHECK(n->getTypeId() == "eq");
    CHECK(n->getLatencySamples() == 0);
}
TEST_CASE("eq: latency is 0")
{
    EqNode n;
    n.setPlayConfigDetails(1, 1, kSr, kBlock);
    n.prepareToPlay(kSr, kBlock);
    CHECK(n.getLatencySamples() == 0);
    CHECK(n.getTypeId() == "eq");
}
