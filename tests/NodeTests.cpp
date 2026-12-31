#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstring>
#include <random>
#include <vector>
#include "engine/Meter.h"
#include "engine/NodeBase.h"
#include "engine/NodeRegistry.h"
#include "AllocHook.h"
#include "ChainHarness.h"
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

// Twice the input, `delay` samples late. Silent at first, as every node with latency.
struct LateDoubleNode : DoubleNode
{
    explicit LateDoubleNode(int delay) : line((size_t) delay) {}
    void prepareToPlay(double, int) override { reset(); resets = 0; setLatencySamples((int) line.size()); }
    void reset() override { std::fill(line.begin(), line.end(), 0.f); at = 0; ++resets; }
    void processNode(juce::AudioBuffer<float>& b) override
    {
        DoubleNode::processNode(b);
        if (line.empty()) return;
        for (int i = 0; i < b.getNumSamples(); ++i) { std::swap(b.getWritePointer(0)[i], line[at]); at = (at + 1) % line.size(); }
    }
    std::vector<float> line;
    size_t at = 0;
    int resets = 0;
};
constexpr int kFade = 240; // 5 ms at 48 kHz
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
TEST_CASE("node: enabling a node with latency keeps the input until its sound arrives")
{
    for (auto [block, before] : { std::pair { 1, 4096 }, { 64, 4096 }, { 4096, 4096 }, { 64, 0 } }) // 0: enabled before the first block
    {
        auto c = test::chainOf(std::make_unique<LateDoubleNode>(337));
        auto& n = *c->node(0);
        n.setBypassed(true);
        c->prepare(48000.0, block);
        test::Tone t { *c, 48000.0, block };
        t.run(before);
        n.setBypassed(false);
        const auto from = (std::ptrdiff_t) t.out.size();
        t.run(4096);
        INFO("block " << block << ", " << before << " samples before");
        CHECK(std::equal(t.in.begin() + from, t.in.begin() + from + 337, t.out.begin() + from));
        CHECK(test::steepest(t.out, (size_t) from) <= 1.05f * 0.2f * 2.f * kPi * 200.f / 48000.f);
        for (size_t i = (size_t) from + 337 + kFade; i < t.out.size(); ++i) REQUIRE(t.out[i] == 2.f * t.in[i - 337]);
    }
}
TEST_CASE("node: bypass is exact and idle after the crossfade")
{
    auto c = test::chainOf(std::make_unique<DoubleNode>());
    auto& n = dynamic_cast<DoubleNode&>(*c->node(0));
    c->prepare(48000.0, 64);
    test::Tone t { *c };
    t.run(640);
    for (size_t i = 0; i < t.out.size(); ++i) REQUIRE(t.out[i] == 2.f * t.in[i]); // enabled at prepare: no ramp
    n.setBypassed(true);
    t.run(256); // the crossfade ends in here
    CHECK(n.calls == 14);
    t.run(640);
    CHECK(n.calls == 14);
    CHECK(n.gainReductionMeter.gainReduction.load() == 0.f);
    CHECK(std::memcmp(t.in.data() + 640 + kFade, t.out.data() + 640 + kFade, (t.in.size() - 640 - kFade) * sizeof(float)) == 0);

    c->prepare(48000.0, 64); // bypassed at prepare: the same from the first sample
    test::Tone t2 { *c };
    t2.run(640);
    CHECK(n.calls == 14);
    CHECK(t2.out == t2.in);

    n.setBypassed(false);
    c->prepare(48000.0, 64);
    test::Tone t3 { *c };
    t3.run(640);
    for (size_t i = 0; i < t3.out.size(); ++i) REQUIRE(t3.out[i] == 2.f * t3.in[i]);
}
TEST_CASE("node: switched back during the crossfade")
{
    for (int latency : { 0, 337 })
    {
        auto c = test::chainOf(std::make_unique<LateDoubleNode>(latency));
        auto& n = dynamic_cast<LateDoubleNode&>(*c->node(0));
        c->prepare(48000.0, 64);
        test::Tone t { *c };
        t.run(4800);
        const float steady = test::steepest(t.out, 2400);
        INFO("latency " << latency);
        const auto from = t.out.size();
        n.setBypassed(true); t.run(100);
        n.setBypassed(false); t.run(kFade);
        for (int i = 0; i < 64; ++i) REQUIRE(t.out[t.out.size() - 64 + (size_t) i] == 2.f * t.in[t.in.size() - 64 + (size_t) i - (size_t) latency]);
        CHECK(n.resets == 0);
        // Faster and slower than the crossfade and the latency, at any moment.
        std::mt19937 rng(1);
        std::uniform_int_distribution<int> length(1, 600);
        for (int k = 0; k < 200; ++k) { n.setBypassed(k % 2 == 0); t.run(length(rng)); }
        CHECK(test::steepest(t.out, from) <= 1.3f * steady);
    }
}
TEST_CASE("node: no allocations while a bypass crossfades")
{
    auto c = test::chainOf(std::make_unique<LateDoubleNode>(100));
    c->prepare(48000.0, 64);
    std::vector<float> x(64, 0.1f);
    allochook::NoAlloc g;
    for (int k = 0; k < 40; ++k)
    {
        if (k % 10 == 0) c->node(0)->setBypassed(k % 20 == 0);
        c->process(x.data(), 64);
    }
    const auto allocs = g.count();
    CHECK(allocs == 0);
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
