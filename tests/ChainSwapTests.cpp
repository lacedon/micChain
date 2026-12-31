#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <chrono>
#include <cmath>
#include <random>
#include <thread>
#include <utility>
#include "AllocHook.h"
#include "ChainHarness.h"
#include "FakePlugin.h"
#include "engine/PluginNode.h"
using namespace micchain;
using namespace micchain::test;

// DC 1.0 in; every chain below has total gain in [1,3]; a crossfade mixes two of them linearly, so output stays in [1,3].
static std::unique_ptr<Chain> randomChain(int k)
{
    switch (k % 5)
    {
        case 0: return gains({ 1.f });
        case 1: return gains({ 1.5f, 2.f });   // 3
        case 2: return gains({ 2.f, 1.5f });   // reordered
        case 3: return gains({ 2.f });
        default: return gains({ 1.f, 1.f, 3.f });
    }
}

TEST_CASE("chain swap: audio thread runs while main thread publishes and collects; no crash/gaps; frees off audio thread")
{
    Tracking::reset();
    {
        Rig r(1.f);
        std::atomic<bool> stop { false };
        std::atomic<long> blocks { 0 }, bad { 0 }, allocs { 0 };
        std::thread audio([&]
        {
            // own buffers: the Rig's are used by the main thread only after join()
            std::vector<float> in(kBlock, 1.f), o0(kBlock), o1(kBlock);
            int len = 1;
            const float* inP[1] = { in.data() };
            float* outP[2] = { o0.data(), o1.data() };
            juce::AudioIODeviceCallbackContext ctx;
            allochook::NoAlloc g;
            while (! stop.load())
            {
                len = len % kBlock + 1; // varying block sizes 2..kBlock
                r.e.audioDeviceIOCallbackWithContext(inP, 1, outP, 2, len, ctx);
                for (int i = 0; i < len; ++i)
                    if (! std::isfinite(o1[(size_t) i]) || o1[(size_t) i] < 1.f - 1e-4f || o1[(size_t) i] > 3.f + 1e-4f) { ++bad; break; }
                ++blocks;
            }
            allocs = g.count();
        });

        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < 400; ++k)
        {
            r.e.publishChain(randomChain(k));
            r.e.collectGarbage();
            std::this_thread::sleep_for(std::chrono::microseconds(100));
        }
        while (blocks.load() < 100 && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(10))
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        stop = true;
        audio.join();

        CHECK(blocks.load() >= 100);
        CHECK(bad.load() == 0);          // finite, never a zero/gap block, never outside [1,3]
        CHECK(allocs.load() == 0);       // audio thread never allocated or freed
        CHECK(Tracking::destroyedElsewhere == 0);

        // device "stopped": finish any crossfade on this thread, then everything but the current chain is freed.
        r.blocks(10);
        r.e.collectGarbage();
        r.e.collectGarbage();
        const int liveNow = Tracking::live;
        CHECK(liveNow >= 1);
        CHECK(liveNow <= 3); // only the last published chain (max 3 nodes) remains
        CHECK(Tracking::destroyedElsewhere == 0);
    }
    CHECK(Tracking::live == 0);          // engine teardown frees the rest
    CHECK(Tracking::destroyedElsewhere == 0);
}

TEST_CASE("chain swap: a chain that finds the graveyard full is kept and freed later (#130)")
{
    Tracking::reset();
    {
        Rig r;
        {
            const Engine::GarbageHold hold(r.e);
            for (int i = 0; i < 70; ++i) { r.e.publishChain(gains({ 1.f })); r.blocks(5); } // more than the graveyard holds
            CHECK(Tracking::live == 70);
        }
        r.e.collectGarbage();
        r.blocks(10); // retires the chain that had no room, then takes over the last one
        r.e.collectGarbage();
        CHECK(Tracking::live == 1);
    }
    CHECK(Tracking::live == 0);
    CHECK(Tracking::destroyedElsewhere == 0);
}

namespace
{
// The input, 200 samples late, and one sample less after each restart: JUCE only writes a latency that changes, and the
// thread sanitizer needs that write to see a read of it on the audio thread.
struct LatePlugin : Fake
{
    void prepareToPlay(double sr, int n) override
    {
        if (std::exchange(started, true) && node.line.size() > 1) node.line.pop_back();
        node.prepareToPlay(sr, n);
        setLatencySamples((int) node.line.size());
    }
    void processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) override { node.processNode(b); }
    LateNode node { 200 };
    bool started = false;
};
}
TEST_CASE("chain swap: chains with latency are replaced and plugins restarted while audio runs; no gap, no allocation")
{
    // Every node only delays, so a constant input must come out unchanged all the time.
    Tracking::reset();
    {
        Rig r;
        r.e.publishChain(nullptr);
        r.blocks(6);
        std::atomic<bool> stop { false };
        std::atomic<long> blocks { 0 }, bad { 0 }, allocs { 0 };
        std::thread audio([&]
        {
            std::vector<float> in(kBlock, 1.f), o0(kBlock), o1(kBlock);
            const float* inP[1] = { in.data() };
            float* outP[2] = { o0.data(), o1.data() };
            allochook::NoAlloc g;
            for (int len = 1; ! stop.load(); len = len % kBlock + 1)
            {
                r.e.audioDeviceIOCallbackWithContext(inP, 1, outP, 2, len, {});
                for (int i = 0; i < len; ++i) if (! (std::abs(o1[(size_t) i] - 1.f) <= 1e-5f)) { ++bad; break; }
                ++blocks;
            }
            allocs = g.count();
        });
        std::mt19937 rng(130);
        const auto t0 = std::chrono::steady_clock::now();
        NodeBase* nodes[2] = {};
        for (int k = 0; k < 3000 || (blocks.load() < 1000 && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(10)); ++k)
        {
            if (rng() % 4 == 0 || k == 0)
            {
                std::vector<std::unique_ptr<NodeBase>> v;
                v.push_back(std::make_unique<LateNode>((int) (rng() % 600)));
                v.push_back(std::make_unique<PluginNode>(std::make_unique<LatePlugin>(), desc("Late", "Test")));
                for (size_t i : { 0u, 1u }) { nodes[i] = v[i].get(); nodes[i]->setBypassed(rng() % 2 == 0); }
                r.e.publishChain(std::make_unique<Chain>(std::move(v)));
            }
            else
            {
                const Engine::GarbageHold hold(r.e);
                auto& n = *nodes[rng() % 2];
                n.setBypassed(! n.isBypassed());
            }
            std::this_thread::sleep_for(std::chrono::microseconds(rng() % 200));
        }
        stop = true;
        audio.join();
        CHECK(blocks.load() >= 1000);
        CHECK(bad.load() == 0);
        CHECK(allocs.load() == 0);
        r.blocks(50);
        r.e.collectGarbage();
        CHECK(Tracking::live == 2); // one LateNode, and the one in the plugin
    }
    CHECK(Tracking::live == 0);
    CHECK(Tracking::destroyedElsewhere == 0);
}
