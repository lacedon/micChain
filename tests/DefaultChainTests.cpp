#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <vector>
#include "AllocHook.h"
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
