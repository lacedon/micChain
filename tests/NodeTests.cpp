#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstring>
#include <vector>
#include "engine/Meter.h"
#include "engine/NodeBase.h"
#include "engine/NodeRegistry.h"
#include "TestNodes.h"
using namespace micchain;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr int N = 480;
constexpr float kPi = 3.14159265358979f;

using test::DoubleNode;

juce::AudioBuffer<float> sine(float amp)
{
    juce::AudioBuffer<float> b(1, N);
    for (int i = 0; i < N; ++i) b.setSample(0, i, amp * std::sin(2.f * kPi * 10.f * (float) i / N)); // 10 whole cycles
    return b;
}
void run(NodeBase& n, juce::AudioBuffer<float>& b) { juce::MidiBuffer m; n.processBlock(b, m); }
}

TEST_CASE("meter: DC block gives peak = |v| and rms = |v|")
{
    std::vector<float> d(N, -0.5f);
    Meter m; m.update(d.data(), N);
    CHECK_THAT(m.peak.load(), WithinAbs(0.5, 1e-6));
    CHECK_THAT(m.rms.load(), WithinAbs(0.5, 1e-6));
}
TEST_CASE("meter: sine peak = amp, rms = amp/sqrt2")
{
    auto b = sine(0.8f);
    Meter m; m.update(b.getReadPointer(0), N);
    CHECK_THAT(m.peak.load(), WithinAbs(0.8, 1e-3));
    CHECK_THAT(m.rms.load(), WithinAbs(0.8 / std::sqrt(2.0), 1e-3));
}
TEST_CASE("meter: reports last block only (no hold)")
{
    std::vector<float> loud(N, 1.f), quiet(N, 0.1f);
    Meter m; m.update(loud.data(), N); m.update(quiet.data(), N);
    CHECK_THAT(m.peak.load(), WithinAbs(0.1, 1e-6));
}
TEST_CASE("meter: silence and empty block are zero; gainReduction defaults 0")
{
    std::vector<float> z(N, 0.f);
    Meter m; m.peak = 1.f; m.update(z.data(), N);
    CHECK(m.peak.load() == 0.f);
    CHECK(m.rms.load() == 0.f);
    m.peak = 1.f; m.update(z.data(), 0);
    CHECK(m.peak.load() == 0.f);
    CHECK(Meter{}.gainReduction.load() == 0.f);
}
TEST_CASE("meter: atomics are lock-free")
{
    CHECK(std::atomic<float>::is_always_lock_free);
}

TEST_CASE("node: only mono in/out layout is accepted")
{
    DoubleNode n;
    using AS = juce::AudioChannelSet;
    juce::AudioProcessor::BusesLayout mono, stereo, mixed;
    mono.inputBuses.add(AS::mono()); mono.outputBuses.add(AS::mono());
    stereo.inputBuses.add(AS::stereo()); stereo.outputBuses.add(AS::stereo());
    mixed.inputBuses.add(AS::mono()); mixed.outputBuses.add(AS::stereo());
    CHECK(n.isBusesLayoutSupported(mono));
    CHECK_FALSE(n.isBusesLayoutSupported(stereo));
    CHECK_FALSE(n.isBusesLayoutSupported(mixed));
    CHECK(n.getTotalNumInputChannels() == 1);
    CHECK(n.getTotalNumOutputChannels() == 1);
}
TEST_CASE("node: type id, defaults")
{
    DoubleNode n;
    CHECK(n.getTypeId() == "test.double");
    CHECK_FALSE(n.hasEditor());
    CHECK(n.getNumPrograms() == 0);
    CHECK_FALSE(n.isBypassed());
}
TEST_CASE("node: processBlock calls processNode and meters input and output")
{
    DoubleNode n; n.prepareToPlay(48000, N);
    auto b = sine(0.25f);
    run(n, b);
    CHECK(n.calls == 1);
    CHECK_THAT(n.inputMeter.peak.load(), WithinAbs(0.25, 1e-3));
    CHECK_THAT(n.outputMeter.peak.load(), WithinAbs(0.5, 1e-3));
    CHECK_THAT(n.inputMeter.rms.load(), WithinAbs(0.25 / std::sqrt(2.0), 1e-3));
    CHECK_THAT(n.outputMeter.rms.load(), WithinAbs(0.5 / std::sqrt(2.0), 1e-3));
    CHECK_THAT(b.getSample(0, 5), WithinAbs(2.0 * 0.25 * std::sin(2.f * kPi * 10.f * 5 / N), 1e-5));
}
TEST_CASE("node: bypass is bit-exact, skips processNode, still meters")
{
    DoubleNode n; n.prepareToPlay(48000, N);
    n.setBypassed(true);
    CHECK(n.isBypassed());
    auto b = sine(0.5f);
    auto orig = b;
    run(n, b);
    CHECK(n.calls == 0);
    CHECK(std::memcmp(b.getReadPointer(0), orig.getReadPointer(0), N * sizeof(float)) == 0);
    CHECK_THAT(n.inputMeter.peak.load(), WithinAbs(0.5, 1e-3));
    CHECK_THAT(n.outputMeter.peak.load(), WithinAbs(0.5, 1e-3));
    n.setBypassed(false);
    run(n, b);
    CHECK(n.calls == 1);
}
TEST_CASE("node: reset runs once, before the first block after a bypass")
{
    struct Resets : DoubleNode { void reset() override { callsAtReset.push_back(calls); } std::vector<int> callsAtReset; };
    Resets n;
    auto b = sine(0.1f);
    run(n, b);
    n.setBypassed(true); n.setBypassed(false); // no block in between: it missed nothing
    run(n, b);
    CHECK(n.callsAtReset.empty());
    n.setBypassed(true); run(n, b); run(n, b);
    CHECK(n.callsAtReset.empty());
    n.setBypassed(false); run(n, b); run(n, b);
    CHECK(n.callsAtReset == std::vector<int> { 2 });
}
TEST_CASE("node: output drops only invalid samples, before the output meter")
{
    struct Emit : DoubleNode
    {
        std::vector<float> out;
        void processNode(juce::AudioBuffer<float>& b) override { std::copy(out.begin(), out.end(), b.getWritePointer(0)); }
    };
    auto emit = [](std::vector<float> v)
    {
        Emit n; n.out = v;
        juce::AudioBuffer<float> b(1, (int) v.size()); b.clear();
        run(n, b);
        CHECK(std::isfinite(n.outputMeter.peak.load()));
        CHECK(std::isfinite(n.outputMeter.rms.load()));
        return std::vector<float>(b.getReadPointer(0), b.getReadPointer(0) + v.size());
    };
    const std::vector<float> good { 0.f, -0.f, 1e-40f, -1e-40f, 0.3f, -1.f, 16.f, 1000.f, -1000.f };
    const auto kept = emit(good);
    CHECK(std::memcmp(kept.data(), good.data(), good.size() * sizeof(float)) == 0);
    CHECK(emit({ std::nanf(""), INFINITY, -INFINITY, 1000.1f, -1e30f, 0.5f }) == std::vector<float> { 0.f, 0.f, 0.f, 0.f, 0.f, 0.5f });
}
TEST_CASE("node: latency reporting")
{
    DoubleNode n;
    CHECK(n.getLatencySamples() == 0);
    n.setLatencySamples(64);
    CHECK(n.getLatencySamples() == 64);
}
TEST_CASE("node: state round-trip restores parameter")
{
    DoubleNode a;
    a.apvts.getParameter("amount")->setValueNotifyingHost(a.apvts.getParameter("amount")->convertTo0to1(7.5f));
    juce::MemoryBlock mb; a.getStateInformation(mb);
    CHECK(mb.getSize() > 0);
    DoubleNode b;
    CHECK_THAT(b.apvts.getRawParameterValue("amount")->load(), WithinAbs(1.0, 1e-6));
    b.setStateInformation(mb.getData(), (int) mb.getSize());
    CHECK_THAT(b.apvts.getRawParameterValue("amount")->load(), WithinAbs(7.5, 1e-4));
}
TEST_CASE("node: setStateInformation ignores garbage")
{
    DoubleNode n;
    const char junk[] = "not xml";
    n.setStateInformation(junk, sizeof junk);
    CHECK_THAT(n.apvts.getRawParameterValue("amount")->load(), WithinAbs(1.0, 1e-6));
}

TEST_CASE("registry: create by id, display name, unknown -> nullptr")
{
    NodeRegistry r;
    r.registerNode("test.double", "Doubler", [] { return std::make_unique<DoubleNode>(); });
    auto n = r.create("test.double");
    REQUIRE(n != nullptr);
    CHECK(n->getTypeId() == "test.double");
    CHECK(r.displayName("test.double") == "Doubler");
    CHECK(r.create("nope") == nullptr);
    CHECK(r.displayName("nope").isEmpty());
}
TEST_CASE("registry: create returns independent instances")
{
    NodeRegistry r;
    r.registerNode("a", "A", [] { return std::make_unique<DoubleNode>(); });
    CHECK(r.create("a").get() != r.create("a").get());
}
TEST_CASE("registry: ids in registration order")
{
    NodeRegistry r;
    CHECK(r.ids().empty());
    for (auto id : { "c", "a", "b" }) r.registerNode(id, id, [] { return std::make_unique<DoubleNode>(); });
    CHECK(r.ids() == std::vector<juce::String> { "c", "a", "b" });
}
TEST_CASE("registry: duplicate id replaces factory and name, keeps position")
{
    NodeRegistry r;
    int which = 0;
    r.registerNode("a", "First", [&] { which = 1; return std::make_unique<DoubleNode>(); });
    r.registerNode("b", "B", [] { return std::make_unique<DoubleNode>(); });
    r.registerNode("a", "Second", [&] { which = 2; return std::make_unique<DoubleNode>(); });
    CHECK(r.ids() == std::vector<juce::String> { "a", "b" });
    CHECK(r.displayName("a") == "Second");
    r.create("a");
    CHECK(which == 2);
}
TEST_CASE("registry: builtIn() is a stable singleton")
{
    CHECK(&NodeRegistry::builtIn() == &NodeRegistry::builtIn());
}
