#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <vector>
#include "AllocHook.h"
#include "ChainHarness.h"
using namespace micchain;
using namespace micchain::test;

TEST_CASE("rt-safety: alloc hook detects allocations (self-check)")
{
    allochook::NoAlloc g;
    // Escape through a volatile so the optimizer can't elide the new/delete pair (allowed since C++14).
    int* volatile p = new int(1);
    delete p;
    CHECK(g.count() == 2);
}
TEST_CASE("rt-safety: Chain::process makes no allocations after prepare")
{
    Tracking::reset();
    auto c = gains({ 2.f, 0.5f, 3.f });
    c->prepare(kSr, kBlock);
    std::vector<float> x(kBlock, 1.f);
    c->process(x.data(), kBlock); // warm-up
    allochook::NoAlloc g;
    for (int i = 0; i < 100; ++i) c->process(x.data(), kBlock);
    CHECK(g.count() == 0);
    CHECK(x[0] != 1.f); // actually processed (guards against a stub passing vacuously)
}
TEST_CASE("rt-safety: Engine callback makes no allocations, incl. swap/crossfade and retirement")
{
    Tracking::reset();
    Rig r;
    r.e.publishChain(gains({ 1.f }));
    r.blocks(6);
    r.e.publishChain(gains({ 2.f, 1.5f }));   // allocation happens here, on the "message thread"
    {
        allochook::NoAlloc g;
        r.blocks(10);                          // pickup + crossfade + retirement
        CHECK(g.count() == 0);
    }
    r.e.publishChain(gains({ 1.f }));
    r.e.publishChain(nullptr);                 // two publishes before the audio thread looks
    {
        allochook::NoAlloc g;
        r.blocks(10);
        CHECK(g.count() == 0);
    }
    r.e.collectGarbage();
    CHECK(r.out1[0] == r.in[0]);               // back to pass-through
}
TEST_CASE("rt-safety: Engine input/output meters track mic and final block, allocation-free")
{
    Tracking::reset();
    Rig r(0.5f);
    r.e.publishChain(gains({ 2.f }));
    r.blocks(1); // adopt the chain (allocation-free too, but keep the check on the steady state)
    {
        allochook::NoAlloc g;
        r.blocks(10); // past the 5 ms crossfade
        CHECK(g.count() == 0);
    }
    CHECK(r.e.inputMeter().peak.load() == 0.5f);
    CHECK(r.e.inputMeter().rms.load() == Catch::Approx(0.5f));
    CHECK(r.e.outputMeter().peak.load() == Catch::Approx(1.f)); // after the chain
    r.e.setRawCompare(true);
    {
        allochook::NoAlloc g;
        r.blocks(10); // past the 10 ms raw crossfade
        CHECK(g.count() == 0);
    }
    CHECK(r.e.outputMeter().peak.load() == Catch::Approx(0.5f)); // raw compare: output meter shows the raw mic
    r.e.audioDeviceStopped();
    CHECK(r.e.inputMeter().peak.load() == 0.f);
    CHECK(r.e.outputMeter().rms.load() == 0.f);
}
