#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cfloat>
#include <cmath>
#include <cstring>
#include "ChainHarness.h"
#include "nodes/BuiltInNodes.h"
using namespace micchain;
using namespace micchain::test;
using Catch::Matchers::WithinAbs;

TEST_CASE("chain: prepare calls prepareToPlay on every node with sr and maxBlock")
{
    Tracking::reset();
    auto c = gains({ 1.f, 2.f, 3.f });
    CHECK_FALSE(c->isPrepared());
    c->prepare(44100.0, 256);
    CHECK(c->isPrepared());
    REQUIRE(c->size() == 3);
    for (size_t i = 0; i < 3; ++i)
    {
        auto* n = static_cast<GainNode*>(c->node(i));
        CHECK(n->prepareCalls == 1);
        CHECK(n->preparedSr == 44100.0);
        CHECK(n->preparedBlock == 256);
    }
}
TEST_CASE("chain: process runs nodes in order")
{
    Tracking::reset();
    std::vector<std::unique_ptr<NodeBase>> a, b;           // a: (x*2)+1   b: (x+1)*2
    a.push_back(std::make_unique<GainNode>(2.f)); a.push_back(std::make_unique<AddNode>(1.f));
    b.push_back(std::make_unique<AddNode>(1.f));  b.push_back(std::make_unique<GainNode>(2.f));
    Chain ca(std::move(a)), cb(std::move(b));
    ca.prepare(kSr, kBlock); cb.prepare(kSr, kBlock);
    std::vector<float> x(kBlock, 3.f), y(kBlock, 3.f);
    ca.process(x.data(), kBlock);
    cb.process(y.data(), kBlock);
    for (int i = 0; i < kBlock; ++i) { CHECK_THAT(x[(size_t) i], WithinAbs(7.0, 1e-6)); CHECK_THAT(y[(size_t) i], WithinAbs(8.0, 1e-6)); }
}
TEST_CASE("chain: empty chain leaves the signal bit-exact")
{
    Chain c({});
    c.prepare(kSr, kBlock);
    std::vector<float> x(kBlock), orig;
    for (int i = 0; i < kBlock; ++i) x[(size_t) i] = std::sin(0.3f * (float) i);
    orig = x;
    c.process(x.data(), kBlock);
    CHECK(std::memcmp(x.data(), orig.data(), sizeof(float) * kBlock) == 0);
    CHECK(c.totalLatencySamples() == 0);
}
TEST_CASE("chain: handles blocks shorter than maxBlock")
{
    Tracking::reset();
    auto c = gains({ 2.f }); c->prepare(kSr, kBlock);
    std::vector<float> x(kBlock, 1.f);
    c->process(x.data(), 10);
    CHECK(x[9] == 2.f);
    CHECK(x[10] == 1.f);
}
TEST_CASE("chain: totalLatencySamples sums node latencies")
{
    Tracking::reset();
    std::vector<std::unique_ptr<NodeBase>> v;
    for (int l : { 0, 32, 100 }) { auto n = std::make_unique<GainNode>(1.f); n->setLatencySamples(l); v.push_back(std::move(n)); }
    Chain c(std::move(v));
    CHECK(c.totalLatencySamples() == 132);
}
TEST_CASE("chain: owns nodes and destroys them with itself")
{
    Tracking::reset();
    { auto c = gains({ 1.f, 1.f }); CHECK(Tracking::live == 2); }
    CHECK(Tracking::live == 0);
}

TEST_CASE("engine+chain: no chain published = bit-exact pass-through")
{
    Rig r(0.37f);
    r.block();
    CHECK(std::memcmp(r.out1.data(), r.in.data(), sizeof(float) * kBlock) == 0);
    CHECK(r.out0[0] == 0.f);
}
TEST_CASE("engine+chain: published chain processes mic before the output copy; input untouched")
{
    Tracking::reset();
    Rig r(0.5f);
    r.e.publishChain(gains({ 2.f }));
    r.blocks(6); // > 5 ms crossfade at 64-sample blocks
    for (float v : r.out1) CHECK_THAT(v, WithinAbs(1.0, 1e-5));
    CHECK(r.out0[0] == 0.f);
    CHECK(r.in[0] == 0.5f); // engine must not modify the device input buffer
}
TEST_CASE("engine+chain: publishChain prepares the chain with the engine's sr/maxBlock")
{
    Tracking::reset();
    Rig r;
    auto c = gains({ 1.f });
    auto* node = static_cast<GainNode*>(c->node(0));
    r.e.publishChain(std::move(c));
    CHECK(node->prepareCalls >= 1);
    CHECK(node->preparedSr == kSr);
    CHECK(node->preparedBlock == kBlock);
    r.blocks(6);
}
TEST_CASE("engine+chain: crossfadeSamples is ~5 ms")
{
    Rig r;
    CHECK(r.e.crossfadeSamples() == 240);
}
TEST_CASE("engine+chain: empty chain published = pass-through; nullptr publish returns to pass-through")
{
    Tracking::reset();
    Rig r(0.25f);
    r.e.publishChain(std::make_unique<Chain>(std::vector<std::unique_ptr<NodeBase>> {}));
    r.blocks(6);
    CHECK(std::memcmp(r.out1.data(), r.in.data(), sizeof(float) * kBlock) == 0);
    r.e.publishChain(gains({ 4.f }));
    r.blocks(6);
    CHECK_THAT(r.out1[0], WithinAbs(1.0, 1e-5));
    r.e.publishChain(nullptr);
    r.blocks(6);
    CHECK(std::memcmp(r.out1.data(), r.in.data(), sizeof(float) * kBlock) == 0);
}

TEST_CASE("crossfade: gain 1 -> 2 on DC ramps monotonically and linearly over ~5 ms")
{
    Tracking::reset();
    Rig r(0.5f);
    r.e.publishChain(gains({ 1.f }));
    r.blocks(6);
    REQUIRE_THAT(r.out1[kBlock - 1], WithinAbs(0.5, 1e-5));

    r.e.publishChain(gains({ 2.f }));
    std::vector<float> s;
    for (int b = 0; b < 8; ++b) { r.block(); s.insert(s.end(), r.out1.begin(), r.out1.end()); } // 512 samples
    const float eps = 2.f * 0.5f / 240.f; // 2x the ideal per-sample step
    CHECK(std::abs(s[0] - 0.5f) <= eps);                       // no jump at the start
    for (size_t i = 1; i < s.size(); ++i)
    {
        CHECK(s[i] >= s[i - 1] - 1e-6f);                       // monotonic
        CHECK(s[i] - s[i - 1] <= eps);                         // no jump
    }
    CHECK_THAT(s[119], WithinAbs(0.75, 0.03));                 // linear midpoint at ~120 samples
    CHECK(s[200] < 1.0f - 1e-4f);                              // still ramping
    CHECK(s[300] >= 1.0f - 1e-5f);                             // done by ~5 ms (+ one block of slack)
    CHECK(s.back() == s[300]);
    CHECK_THAT(s.back(), WithinAbs(1.0, 1e-5));
}
TEST_CASE("crossfade: old chain is retired only after the crossfade completes, and freed by collectGarbage")
{
    Tracking::reset();
    Rig r;
    r.e.publishChain(gains({ 1.f }));
    r.blocks(6);
    r.e.collectGarbage();
    REQUIRE(Tracking::live == 1);

    r.e.publishChain(gains({ 2.f }));
    CHECK(Tracking::live == 2);
    r.block();                       // 64 of 240 crossfade samples
    r.e.collectGarbage();
    CHECK(Tracking::live == 2);      // old chain still needed by the audio thread
    r.blocks(5);                     // crossfade done
    CHECK(Tracking::live == 2);      // callback never frees
    r.e.collectGarbage();
    CHECK(Tracking::live == 1);
    CHECK(Tracking::destroyedElsewhere == 0);
}
TEST_CASE("crossfade: engine destruction frees all chains, including a pending one")
{
    Tracking::reset();
    {
        Rig r;
        r.e.publishChain(gains({ 1.f }));
        r.blocks(6);
        r.e.publishChain(gains({ 2.f }));
        r.e.publishChain(gains({ 3.f })); // supersedes a chain the audio thread never saw
        CHECK(Tracking::live >= 1);
    }
    CHECK(Tracking::live == 0);
}

TEST_CASE("engine: a chain superseded before the audio thread adopts it stays alive until collectGarbage")
{
    Tracking::reset();
    Rig r; // no block(): audio is stopped
    r.e.publishChain(gains({ 1.f }));
    r.e.publishChain(gains({ 2.f }));
    CHECK(Tracking::live == 2);
    r.e.collectGarbage();
    CHECK(Tracking::live == 1);
}

TEST_CASE("crossfade: publish landing mid-crossfade waits; output stays continuous; all chains freed")
{
    Tracking::reset();
    {
        Rig r(0.5f);
        r.e.publishChain(gains({ 1.f }));
        r.blocks(6);
        r.e.publishChain(gains({ 2.f }));
        r.block();                                  // 64 of 240 samples
        r.e.publishChain(gains({ 4.f }));           // lands mid-fade
        std::vector<float> s;
        for (int b = 0; b < 16; ++b) { r.block(); s.insert(s.end(), r.out1.begin(), r.out1.end()); }
        const float eps = 2.f * 1.5f / 240.f;       // 2x the steepest ideal step (1 -> 4 at 0.5 DC is the larger ramp)
        for (size_t i = 1; i < s.size(); ++i) CHECK(std::abs(s[i] - s[i - 1]) <= eps);
        CHECK_THAT(s.back(), WithinAbs(2.0, 1e-5)); // ended on the last published chain (0.5 * 4)
        r.e.collectGarbage();
        CHECK(Tracking::live == 1);
    }
    CHECK(Tracking::live == 0);
    CHECK(Tracking::destroyedElsewhere == 0);
}
TEST_CASE("engine: prepare again (device restart) re-prepares live and pending chains")
{
    Tracking::reset();
    Rig r;
    auto c = gains({ 2.f });
    auto* node = static_cast<TrackedNode*>(c->node(0));
    r.e.publishChain(std::move(c));
    r.blocks(2);
    r.e.prepare(44100.0, 128);
    CHECK(node->preparedSr == 44100.0);
    CHECK(node->preparedBlock == 128);
    CHECK(r.e.crossfadeSamples() == 221);
}

TEST_CASE("chain: totalLatencySamples skips bypassed nodes")
{
    std::vector<std::unique_ptr<NodeBase>> v;
    for (int l : { 10, 20 }) { auto n = std::make_unique<GainNode>(1.f); n->setLatencySamples(l); v.push_back(std::move(n)); }
    v[1]->setBypassed(true);
    Chain c(std::move(v));
    CHECK(c.totalLatencySamples() == 10);
}
namespace
{
// Passes audio through and overwrites one sample of the whole run with `value`.
struct FaultNode : NodeBase
{
    FaultNode(float v, int at) : NodeBase(oneParamLayout()), value(v), left(at) {}
    juce::String getTypeId() const override { return "test.fault"; }
    void processNode(juce::AudioBuffer<float>& b) override
    {
        const int n = b.getNumSamples();
        if (left >= 0 && left < n) b.setSample(0, left, value);
        left -= n;
    }
    float value; int left;
};
constexpr int kBadAt = 24000 + 17;
const std::vector<float> kBadValues { std::nanf(""), INFINITY, -INFINITY, 1e30f, -FLT_MAX };

// 2 s of a 200 Hz tone, on for 250 ms and off for 250 ms so detectors have to move. micValue goes into a silent part of the input.
std::vector<float> runFault(const std::vector<juce::String>& ids, float nodeValue, float micValue, bool faultNode = true)
{
    std::vector<std::unique_ptr<NodeBase>> v;
    if (faultNode) v.push_back(std::make_unique<FaultNode>(nodeValue, kBadAt));
    for (auto& id : ids) v.push_back(NodeRegistry::builtIn().create(id));
    Chain c(std::move(v));
    c.prepare(kSr, kBlock);
    std::vector<float> x(96000);
    for (size_t i = 0; i < x.size(); ++i) x[i] = (i / 12000) % 2 == 0 ? 0.5f * std::sin(0.02618f * (float) i) : 0.f;
    x[(size_t) kBadAt - 6000] = micValue;
    for (size_t i = 0; i < x.size(); i += kBlock) c.process(x.data() + i, kBlock);
    return x;
}
bool sameBits(const std::vector<float>& a, const std::vector<float>& b) { return std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0; }
}
TEST_CASE("chain: an invalid sample from a node acts as one silent sample for every built-in node")
{
    for (auto& id : NodeRegistry::builtIn().ids())
        for (float bad : kBadValues)
        {
            INFO(id << " " << bad);
            CHECK(sameBits(runFault({ id }, bad, 0.f), runFault({ id }, 0.f, 0.f)));
        }
}
TEST_CASE("chain: an invalid microphone sample acts as one silent sample")
{
    // No FaultNode: its cleaned output would hide a missing check on the chain's input. Each stateful node goes first once.
    for (const char* first : { "gate", "eq", "compressor" })
        for (float bad : kBadValues)
        {
            INFO(first << " " << bad);
            CHECK(sameBits(runFault({ first }, 0.f, bad, false), runFault({ first }, 0.f, 0.f, false)));
        }
}
TEST_CASE("chain: the default chain recovers from one bad plugin sample")
{
    const std::vector<juce::String> ids { "gain", "gate", "eq", "compressor", "limiter" };
    const auto clean = runFault(ids, 0.5f * std::sin(0.02618f * (float) kBadAt), 0.f);
    for (float bad : { std::nanf(""), INFINITY, 1e30f, 999.f })
    {
        const auto y = runFault(ids, bad, 0.f);
        float worst = 0.f; // from 1 s after the bad sample
        for (size_t i = (size_t) kBadAt + 48000; i < y.size(); ++i) worst = std::max(worst, std::isfinite(y[i]) ? std::abs(y[i] - clean[i]) : 99.f);
        INFO(bad);
        CHECK(worst < 1e-3f);
    }
}
