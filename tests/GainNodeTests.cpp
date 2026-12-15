#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <vector>
#include "AllocHook.h"
#include "engine/NodeRegistry.h"
#include "nodes/BuiltInNodes.h"
#include "nodes/GainNode.h"
using namespace micchain;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace
{
constexpr double kSr = 48000.0;
constexpr int kBlock = 480;

void setParam(NodeBase& n, const char* id, float plain)
{
    auto* p = n.apvts.getParameter(id);
    REQUIRE(p != nullptr);
    p->setValueNotifyingHost(p->convertTo0to1(plain));
}
juce::AudioBuffer<float> run(NodeBase& n, float v, int blocks = 1)
{
    juce::AudioBuffer<float> b(1, kBlock * blocks);
    for (int i = 0; i < b.getNumSamples(); ++i) b.setSample(0, i, v);
    juce::MidiBuffer m;
    for (int k = 0; k < blocks; ++k)
    {
        juce::AudioBuffer<float> blk(b.getArrayOfWritePointers(), 1, k * kBlock, kBlock);
        n.processBlock(blk, m);
    }
    return b;
}
struct Prepared
{
    GainNode n;
    Prepared() { n.setPlayConfigDetails(1, 1, kSr, kBlock); n.prepareToPlay(kSr, kBlock); }
};
// Settle smoother after a param change (>> 20 ms), returns last output for DC input 1.0
float settled(Prepared& p) { auto b = run(p.n, 1.f, 10); return b.getSample(0, b.getNumSamples() - 1); }
}

TEST_CASE("gain: identity, typeId, params, latency")
{
    Prepared p;
    CHECK(p.n.getTypeId() == "gain");
    CHECK(p.n.getLatencySamples() == 0);
    CHECK(p.n.apvts.getParameter("gain") != nullptr);
    CHECK(p.n.apvts.getParameter("invert") != nullptr);
    auto* g = p.n.apvts.getParameter("gain");
    CHECK_THAT(g->convertFrom0to1(0.f), WithinAbs(-24.0, 1e-4));
    CHECK_THAT(g->convertFrom0to1(1.f), WithinAbs(24.0, 1e-4));
    CHECK_THAT(g->convertFrom0to1(g->getDefaultValue()), WithinAbs(0.0, 1e-4));
    CHECK(p.n.apvts.getParameter("invert")->getDefaultValue() == 0.f);
}
TEST_CASE("gain: defaults are unity (null test)")
{
    Prepared p;
    juce::AudioBuffer<float> b(1, kBlock);
    for (int i = 0; i < kBlock; ++i) b.setSample(0, i, std::sin(0.05f * (float) i) * 0.7f);
    auto ref = b;
    juce::MidiBuffer m;
    p.n.processBlock(b, m);
    for (int i = 0; i < kBlock; ++i) CHECK_THAT(b.getSample(0, i), WithinAbs(ref.getSample(0, i), 1e-6));
}
TEST_CASE("gain: +6 dB is x1.995, -24 dB is x0.0631")
{
    Prepared p;
    setParam(p.n, "gain", 6.f);
    CHECK_THAT(settled(p), WithinRel(1.9953f, 1e-3f));
    setParam(p.n, "gain", -24.f);
    CHECK_THAT(settled(p), WithinRel(0.0630957f, 1e-3f));
}
TEST_CASE("gain: invert flips sign, composes with gain")
{
    Prepared p;
    setParam(p.n, "invert", 1.f);
    CHECK_THAT(settled(p), WithinAbs(-1.0, 1e-6));
    setParam(p.n, "gain", 6.f);
    CHECK_THAT(settled(p), WithinRel(-1.9953f, 1e-3f));
}
TEST_CASE("gain: step 0 -> +12 dB ramps monotonically, no jump, reaches target")
{
    Prepared p;
    run(p.n, 1.f, 2); // settle at unity
    setParam(p.n, "gain", 12.f);
    auto b = run(p.n, 1.f, 4); // 40 ms
    const float target = std::pow(10.f, 12.f / 20.f);
    float prev = 1.f, maxStep = 0.f;
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        float s = b.getSample(0, i);
        CHECK(s >= prev - 1e-6f);               // monotonic non-decreasing
        CHECK(s <= target + 1e-4f);             // no overshoot
        maxStep = std::max(maxStep, s - prev);
        prev = s;
    }
    CHECK(maxStep < 0.01f);                      // a hard step would be ~3
    CHECK(b.getSample(0, 0) < 1.1f);             // doesn't jump at the first sample
    CHECK(b.getSample(0, 0) > 0.99f);
    CHECK_THAT(b.getSample(0, b.getNumSamples() - 1), WithinRel(target, 1e-3f)); // done after ramp time
    CHECK(b.getSample(0, 100) < target * 0.9f);  // ~2 ms in, still ramping
}
TEST_CASE("gain: parameter set via apvts is picked up by processBlock")
{
    Prepared p;
    CHECK_THAT(settled(p), WithinAbs(1.0, 1e-6));
    setParam(p.n, "gain", -6.f);
    CHECK_THAT(settled(p), WithinRel(0.50119f, 1e-3f));
    setParam(p.n, "gain", 0.f);
    CHECK_THAT(settled(p), WithinAbs(1.0, 1e-4));
}
TEST_CASE("gain: bypass passes signal untouched")
{
    Prepared p;
    setParam(p.n, "gain", 12.f);
    p.n.setBypassed(true);
    CHECK_THAT(settled(p), WithinAbs(1.0, 1e-6));
}
TEST_CASE("gain: state round-trip restores params")
{
    Prepared a;
    setParam(a.n, "gain", -9.f);
    setParam(a.n, "invert", 1.f);
    juce::MemoryBlock mb;
    a.n.getStateInformation(mb);
    Prepared b;
    b.n.setStateInformation(mb.getData(), (int) mb.getSize());
    CHECK_THAT(b.n.apvts.getParameter("gain")->convertFrom0to1(b.n.apvts.getParameter("gain")->getValue()),
               WithinAbs(-9.0, 1e-3));
    CHECK(b.n.apvts.getParameter("invert")->getValue() > 0.5f);
    CHECK_THAT(settled(b), WithinRel(-0.35481f, 1e-3f)); // restored state is actually applied
}
TEST_CASE("gain: no allocations in processBlock after prepare (also while ramping)")
{
    Prepared p;
    juce::AudioBuffer<float> b(1, kBlock);
    juce::MidiBuffer m;
    for (int i = 0; i < kBlock; ++i) b.setSample(0, i, 1.f);
    p.n.processBlock(b, m); // warm-up
    setParam(p.n, "gain", 12.f);
    setParam(p.n, "invert", 1.f);
    allochook::NoAlloc g;
    for (int k = 0; k < 20; ++k) p.n.processBlock(b, m);
    CHECK(g.count() == 0);
    CHECK(b.getSample(0, 0) != 1.f); // actually processed (guards against stub passing vacuously)
}
TEST_CASE("registry: builtIn contains gain and creates GainNode")
{
    auto& r = NodeRegistry::builtIn();
    auto ids = r.ids();
    CHECK(std::find(ids.begin(), ids.end(), juce::String("gain")) != ids.end());
    CHECK(r.displayName("gain") == "Gain");
    auto n = r.create("gain");
    REQUIRE(n != nullptr);
    CHECK(n->getTypeId() == "gain");
    CHECK(&NodeRegistry::builtIn() == &r);              // stable singleton
    CHECK(NodeRegistry::builtIn().ids().size() == ids.size()); // not re-registered on each call
}
TEST_CASE("registerBuiltInNodes: registers gain into a fresh registry")
{
    NodeRegistry r;
    registerBuiltInNodes(r);
    CHECK(r.create("gain") != nullptr);
    CHECK(r.displayName("gain") == "Gain");
}
