#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <vector>
#include "AllocHook.h"
#include "ChainHarness.h"
#include "nodes/BuiltInNodes.h"
using namespace micchain;

namespace
{
NodeRegistry reg() { NodeRegistry r; registerBuiltInNodes(r); return r; }
std::vector<float> sine(float amp, int n)
{
    std::vector<float> x((size_t) n);
    for (int i = 0; i < n; ++i) x[(size_t) i] = amp * std::sin(6.2831853f * 1000.f * (float) i / 48000.f);
    return x;
}
}

TEST_CASE("default chain: order is gain, gate, eq, compressor, limiter, zero latency")
{
    auto c = makeDefaultChain(reg());
    REQUIRE(c != nullptr);
    REQUIRE(c->size() == 5);
    const char* ids[] = { "gain", "gate", "eq", "compressor", "limiter" };
    for (size_t i = 0; i < 5; ++i) CHECK(c->node(i)->getTypeId() == ids[i]);
    CHECK(c->totalLatencySamples() == 0);
}
TEST_CASE("default chain: -20 dBFS sine is finite, bounded by the limiter ceiling, not muted")
{
    auto c = makeDefaultChain(reg());
    c->prepare(48000.0, 64);
    auto x = sine(0.1f, 48000);
    float peak = 0.f;
    for (int i = 0; i < 48000; i += 64)
    {
        c->process(x.data() + i, 64);
        if (i >= 24000) for (int k = 0; k < 64; ++k) { REQUIRE(std::isfinite(x[(size_t) (i + k)])); peak = std::max(peak, std::abs(x[(size_t) (i + k)])); }
    }
    CHECK(peak <= std::pow(10.f, -1.f / 20.f));
    CHECK(peak > 0.03f);
}
TEST_CASE("default chain: no allocations in process after prepare")
{
    auto c = makeDefaultChain(reg());
    c->prepare(48000.0, 64);
    auto x = sine(0.1f, 64);
    c->process(x.data(), 64);
    allochook::NoAlloc g;
    for (int i = 0; i < 100; ++i) c->process(x.data(), 64);
    CHECK(g.count() == 0);
}

// Runs over the registry on purpose: a new node with a delay or filter fails here until it overrides reset().
TEST_CASE("built-in nodes: enabling a bypassed node plays nothing it heard before")
{
    const auto r = reg();
    for (auto& id : r.ids())
    {
        DYNAMIC_SECTION(id)
        {
            constexpr double sr = 48000.0; constexpr int block = 64;
            auto n = r.create(id);
            for (auto [param, value] : { std::pair { "b1_on", 1.f }, { "b3_gain", 6.f }, { "lookahead", 3.f } }) // else EQ is flat and Limiter has no delay
                if (auto* p = n->apvts.getParameter(param)) p->setValueNotifyingHost(p->convertTo0to1(value));
            n->setPlayConfigDetails(1, 1, sr, block);
            n->prepareToPlay(sr, block);

            std::mt19937 rng(1); std::uniform_real_distribution<float> noise(-0.25f, 0.25f);
            juce::AudioBuffer<float> b(1, block); juce::MidiBuffer m;
            auto loud = [&] { for (int i = 0; i < block; ++i) b.setSample(0, i, noise(rng)); };
            for (int k = 0; k < 200; ++k) { loud(); n->processBlock(b, m); }
            n->setBypassed(true);
            loud(); n->processBlock(b, m);
            CHECK(n->gainReductionMeter.gainReduction.load() == 0.f);

            n->setBypassed(false);
            float peak = 0.f;
            allochook::NoAlloc g;
            for (int k = 0; k < 100; ++k) { b.clear(); n->processBlock(b, m); peak = std::max(peak, b.getMagnitude(0, block)); }
            const auto allocs = g.count();
            CHECK(allocs == 0);
            CHECK(peak == 0.f);
        }
    }
}

// Also over the registry: a new node that is not audible at its defaults fails here until it has settings below.
TEST_CASE("built-in nodes: switching a node on or off makes no step")
{
    using Settings = std::map<juce::String, double>;
    const std::map<juce::String, std::vector<Settings>> audible {
        { "gain", { { { "gain", 12 } }, { { "gain", 12 }, { "invert", 1 } } } },
        { "gate", { {}, { { "threshold", 0 } } } },
        { "eq", { { { "b3_gain", 12 } } } },
        { "compressor", { { { "makeup", 12 } } } },
        { "limiter", { { { "ceiling", -24 } }, { { "ceiling", -24 }, { "lookahead", 3 } } } },
        { "deesser", { { { "threshold", -60 }, { "range", 24 } } } },
    };
    const auto r = reg();
    for (auto& id : r.ids())
    {
        const auto known = audible.find(id);
        for (auto& settings : known != audible.end() ? known->second : std::vector<Settings> { {} })
            for (auto [sr, block] : { std::pair { 48000.0, 64 }, { 44100.0, 512 }, { 192000.0, 32 } })
            {
                auto c = test::chainOf(r.create(id));
                auto& n = *c->node(0);
                for (auto& [param, value] : settings) test::set(n, param, value);
                c->prepare(sr, block);
                INFO(id << " " << (settings.empty() ? juce::String("defaults") : settings.begin()->first) << " at " << sr << "/" << block);
                CHECK(test::worstStep(*c, [&](double off) { n.setBypassed(off > 0.5); }, 1, sr, block) <= 1.3f);
                if (known != audible.end()) continue;
                test::Tone t { *c, sr, block };
                n.setBypassed(false);
                t.run((int) sr / 10);
                CHECK(t.out != t.in);
            }
    }
}
