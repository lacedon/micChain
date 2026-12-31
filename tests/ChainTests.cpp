#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include "AllocHook.h"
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
namespace
{
using Nodes = std::vector<std::unique_ptr<NodeBase>>;
std::unique_ptr<NodeBase> late(int samples, bool bypassed = false)
{
    auto n = std::make_unique<LateNode>(samples);
    n->setBypassed(bypassed);
    return n;
}
std::unique_ptr<Chain> twoOf(std::unique_ptr<NodeBase> a, std::unique_ptr<NodeBase> b)
{
    Nodes v;
    v.push_back(std::move(a)); v.push_back(std::move(b));
    return std::make_unique<Chain>(std::move(v));
}
std::unique_ptr<Chain> builtIn(const juce::String& id, double lookahead = 0.0)
{
    auto n = NodeRegistry::builtIn().create(id);
    if (lookahead > 0.0) set(*n, "lookahead", lookahead);
    return chainOf(std::move(n));
}

// A sine (200 Hz) through the engine.
struct EngineTone
{
    double sr = kSr;
    int block = kBlock;
    Engine e {};
    std::vector<float> in {}, out {};
    EngineTone(double rate, int size, std::unique_ptr<Chain> first) : sr(rate), block(size)
    {
        e.setRouting(0, { 0 });
        e.prepare(sr, block);
        e.publishChain(std::move(first));
        run((int) (0.3 * sr));
    }
    void run(int n)
    {
        for (int len; n > 0; n -= len)
        {
            len = std::min(n, block);
            const auto at = in.size();
            for (int i = 0; i < len; ++i) in.push_back(0.1f * (float) std::sin(juce::MathConstants<double>::twoPi * 200.0 * (double) in.size() / sr));
            out.resize(in.size());
            const float* i[1] = { in.data() + at };
            float* o[1] = { out.data() + at };
            e.audioDeviceIOCallbackWithContext(i, 1, o, 1, len, {});
        }
    }
};

// `change` at 20 points of the wave. CHECKs that the sine gets no steeper (step), quieter (gap) or louder than before and after.
void checkSmooth(const std::function<std::unique_ptr<Chain>()>& first, const std::function<void(EngineTone&)>& change, double sr = kSr, int block = kBlock, float limit = 1.3f)
{
    float step = 0.f, louder = 0.f; int gap = 0;
    for (int k = 0; k < 20; ++k)
    {
        EngineTone t { sr, block, first() };
        t.run(1 + (int) (0.0006 * sr) * k);
        const int from = (int) t.out.size(), ms50 = (int) (0.05 * sr);
        change(t);
        t.run((int) (0.4 * sr));
        const std::vector<float> before(t.out.begin() + from - ms50, t.out.begin() + from), after(t.out.end() - ms50, t.out.end()),
                                 during(t.out.begin() + from - 1, t.out.end());
        step = std::max(step, steepest(during, 1) / std::max(steepest(before, 1), steepest(after, 1)));
        louder = std::max(louder, peakDb(during, 0) - std::max(peakDb(before, 0), peakDb(after, 0)));
        int quiet = 0;
        for (float x : during) { quiet = std::abs(x) < 1e-4f ? quiet + 1 : 0; gap = std::max(gap, quiet); }
    }
    INFO(sr << " Hz, blocks of " << block);
    CHECK(step <= limit);
    CHECK(louder <= 0.5f);
    CHECK(gap <= (int) (0.0002 * sr)); // the sine crosses zero
}
}
TEST_CASE("crossfade: a new chain with latency makes no step and no gap")
{
    using Make = std::function<std::unique_ptr<Chain>()>;
    const Make none = [] { return gains({ 1.f }); }, pitch = [] { return builtIn("pitch"); }, limiter = [] { return builtIn("limiter", 3.0); },
               ms7 = [] { return chainOf(late(337)); }, ms85 = [] { return chainOf(late(4096)); };
    struct { const char* name; Make from, to; } cases[] = { { "pitch stays", pitch, pitch }, { "pitch added", none, pitch }, { "lookahead stays", limiter, limiter },
        { "lookahead added", none, limiter }, { "337 stays", ms7, ms7 }, { "337 added", none, ms7 }, { "4096 stays", ms85, ms85 }, { "4096 added", none, ms85 },
        { "337 to 4096", ms7, ms85 }, { "4096 to 337", ms85, ms7 }, { "4096 removed", ms85, none } };
    for (auto& c : cases)
    {
        INFO(c.name);
        checkSmooth(c.from, [&](EngineTone& t) { t.e.publishChain(c.to()); });
    }
    for (auto [sr, block] : { std::pair { 48000.0, 1 }, { 48000.0, 4096 }, { 44100.0, 512 }, { 192000.0, 32 } })
        checkSmooth(ms7, [&](EngineTone& t) { t.e.publishChain(ms7()); }, sr, block);
}
TEST_CASE("crossfade: the old chain plays until the new one has sound")
{
    for (int block : { 1, 64, 337, 4096 })
        for (int latency : { 0, 337, 4096 }) // 0: the crossfade starts at once
        {
            EngineTone t { kSr, block, chainOf(late(500)) };
            const auto from = t.out.size();
            t.e.publishChain(twoOf(late(latency), late(500, true))); // a node that is off is not waited for
            t.run(6000);
            INFO("blocks of " << block << ", latency " << latency);
            for (size_t i = 0; i < 6000; ++i)
            {
                const float mix = juce::jlimit(0.f, 1.f, (float) ((int) i + 1 - latency) / 240.f);
                const float before = t.in[from + i - 500], after = t.in[from + i - (size_t) latency];
                if (mix <= 0.f) REQUIRE(t.out[from + i] == before);
                else if (mix >= 1.f) REQUIRE(t.out[from + i] == after);
                else REQUIRE_THAT(t.out[from + i], WithinAbs(before * (1.f - mix) + after * mix, 1e-6));
            }
        }
}
TEST_CASE("crossfade: the first chain is not delayed")
{
    EngineTone t { kSr, kBlock, chainOf(late(337)) };
    for (size_t i = 0; i < 337; ++i) REQUIRE_THAT(t.out[i], WithinAbs(t.in[i] * std::max(0.f, 1.f - (float) (i + 1) / 240.f), 1e-6));
    Rig r; // the same when audio already ran without a chain
    r.blocks(6);
    r.e.publishChain(chainOf(late(337)));
    r.blocks(2);
    CHECK_THAT(r.out1.back(), WithinAbs(1.f - 128.f / 240.f, 1e-6));
}
TEST_CASE("crossfade: chains published while the new one is still silent")
{
    Tracking::reset();
    const auto none = [] { return gains({ 1.f }); };
    const auto ms7 = [] { return chainOf(late(337)); };
    for (int wait : { 64, 400 }) // before the crossfade, and in it
        checkSmooth(none, [&](EngineTone& t)
        {
            t.e.publishChain(ms7()); t.run(wait);
            t.e.publishChain(chainOf(late(500)));
            t.e.publishChain(chainOf(late(100))); // the last one wins
            t.run(337 + 240 + 100 + 240 + 3 * kBlock);
            CHECK(t.out.back() == t.in[t.in.size() - 1 - 100]);
            t.e.collectGarbage();
            CHECK(Tracking::live == 1);
        });
    checkSmooth(ms7, [&](EngineTone& t)
    {
        for (int k = 0; k < 10; ++k) { t.e.publishChain(k % 2 == 0 ? none() : ms7()); t.run(96); CHECK(Tracking::live <= 5); }
        t.run(2000);
        t.e.collectGarbage();
        CHECK(Tracking::live == 1);
    });
    CHECK(Tracking::live == 0);
}
TEST_CASE("crossfade: a node is switched on or off while its chain is still silent")
{
    // The second node hears the first one's silence, so its own latency comes on top.
    for (int wait : { 0, 128, 448 }) // before the first block, before the crossfade, and in it
        for (bool on : { true, false })
            for (size_t node : { 0u, 1u })
            {
                INFO("node " << node << (on ? " on after " : " off after ") << wait);
                checkSmooth([] { return gains({ 1.f }); }, [&](EngineTone& t)
                {
                    auto c = twoOf(late(337, on && node == 0), late(337, on && node == 1));
                    auto* n = c->node(node);
                    t.e.publishChain(std::move(c)); t.run(wait);
                    n->setBypassed(!on);
                });
            }
}
TEST_CASE("crossfade: a chain is replaced while one of its nodes crossfades")
{
    for (int wait : { 0, 128, 448 })
        for (bool on : { true, false })
        {
            INFO((on ? "on, " : "off, ") << wait);
            checkSmooth([&] { return chainOf(late(337, on)); }, [&](EngineTone& t)
            {
                auto c = chainOf(late(337, on));
                auto* n = c->node(0);
                t.e.publishChain(std::move(c)); t.run(1000);
                n->setBypassed(!on); t.run(wait);
                t.e.publishChain(chainOf(late(337, !on)));
            }, kSr, kBlock, 1.5f); // off, 0: the node and the engine crossfade to the same input at once, so it gets there faster
        }
}
TEST_CASE("crossfade: any chains, latencies, switches, mutes and block sizes in any order")
{
    // Every node only delays, so a constant input must come out as from an engine without a chain all the time: no gap, no peak.
    Tracking::reset();
    {
        Rig r, noChain;
        r.e.publishChain(nullptr);
        r.blocks(6);
        std::mt19937 rng(130);
        const auto upTo = [&](int n) { return (int) (rng() % (unsigned) (n + 1)); };
        NodeBase* nodes[2] = {};
        float off = 0.f;
        long allocs = 0;
        for (int k = 0; k < 4000; ++k)
        {
            if (upTo(3) == 0)
            {
                auto c = twoOf(late(upTo(1) * upTo(900), upTo(1) == 0), late(upTo(1) * upTo(900), upTo(1) == 0));
                for (size_t i : { 0u, 1u }) nodes[i] = c->node(i);
                r.e.publishChain(std::move(c));
            }
            else if (auto* n = nodes[upTo(1)]) n->setBypassed(!n->isBypassed());
            const bool raw = upTo(3) == 0, mute = upTo(7) == 0;
            for (auto* e : { &r.e, &noChain.e }) { e->setRawCompare(raw); e->setMuted(mute); }
            for (int left = upTo(700); left > 0;)
            {
                const int len = std::min(left, 1 + upTo(kBlock - 1));
                allochook::NoAlloc g;
                r.e.audioDeviceIOCallbackWithContext(r.inP, 1, r.outP, 2, len, {});
                allocs += g.count();
                noChain.e.audioDeviceIOCallbackWithContext(noChain.inP, 1, noChain.outP, 2, len, {});
                for (size_t i = 0; i < (size_t) len; ++i) off = std::max(off, std::abs(r.out1[i] - noChain.out1[i]));
                left -= len;
            }
            REQUIRE(Tracking::live <= 10); // current, fading, pending, and what the last publish left
        }
        CHECK(off <= 1e-5f);
        CHECK(allocs == 0);
    }
    CHECK(Tracking::live == 0);
    CHECK(Tracking::destroyedElsewhere == 0);
}
TEST_CASE("crossfade: after an audio start the replaced chain is not heard for the latency of the new one")
{
    // Every chain starts empty, so there is no sound to bridge the latency with. Only the usual 5 ms are left.
    Tracking::reset();
    enum When { whileStopped, inTheWait, inTheFade, inTheWaitAndAgain };
    for (int latency : { 0, 337, 4096, 48000 })
        for (auto when : { whileStopped, inTheWait, inTheFade, inTheWaitAndAgain })
            for (bool muted : { false, true })
            {
                EngineTone t { kSr, kBlock, gains({ 2.f }) };
                if (when == inTheWaitAndAgain) { t.e.publishChain(twoOf(late(337), std::make_unique<GainNode>(3.f))); t.run(128); }
                t.e.publishChain(chainOf(late(latency)));
                if (when == inTheWait) t.run(std::min(latency, 128));
                if (when == inTheFade) t.run(latency + 128);
                t.e.setMuted(muted);
                t.e.prepare(44100.0, 128);
                t.block = 128;
                const auto from = t.out.size();
                if (muted) { t.run(128); t.e.setMuted(false); t.run(441); } // 10 ms until it is unmuted
                t.run(latency + 1024);
                INFO("latency " << latency << ", when " << when << ", muted " << muted);
                for (size_t i = muted ? 569 : 221; i < t.out.size() - from; ++i)
                    REQUIRE(t.out[from + i] == (i < (size_t) latency ? 0.f : t.in[from + i - (size_t) latency]));
                t.e.collectGarbage();
                CHECK(Tracking::live == 1);
            }
}
TEST_CASE("crossfade: the wait uses the latency from prepare, at most 1 s per node")
{
    struct Reports : GainNode
    {
        explicit Reports(int l) : GainNode(1.f), latency(l) {}
        void prepareToPlay(double, int) override { setLatencySamples(latency); }
        int latency;
    };
    constexpr int most = std::numeric_limits<int>::max(), least = std::numeric_limits<int>::min();
    struct { int a, b; size_t wait; } cases[] = { { most, most, 96000 }, { most, 100, 48100 }, { 48000, 0, 48000 }, { -5000, 337, 337 }, { least, least, 0 } };
    for (auto& c : cases)
    {
        INFO(c.a << " and " << c.b);
        EngineTone t { kSr, 512, gains({ 2.f }) };
        const auto from = t.out.size();
        auto chain = twoOf(std::make_unique<Reports>(c.a), std::make_unique<Reports>(c.b));
        auto* node = chain->node(1);
        t.e.publishChain(std::move(chain));
        node->setLatencySamples(20000); // as a plugin's restart does on another thread: the audio thread must not read it
        t.run((int) c.wait + 240);
        for (size_t i = 0; i < c.wait; ++i) REQUIRE(t.out[from + i] == 2.f * t.in[from + i]);
        CHECK(t.out.back() == t.in.back());
        t.e.publishChain(gains({ 3.f })); // a later edit is taken over
        t.run(512 + 240);
        CHECK(t.out.back() == 3.f * t.in.back());
    }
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
