#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <thread>
#include <chrono>
#include <CoreAudio/CoreAudio.h>
#include "engine/Engine.h"
#include "engine/DeviceSetup.h"
using namespace micchain;

namespace
{
constexpr int N = 64;
struct Bufs
{
    std::vector<std::vector<float>> in, out;
    std::vector<const float*> inP; std::vector<float*> outP;
    Bufs(int nIn, int nOut)
    {
        in.assign(nIn, std::vector<float>(N)); out.assign(nOut, std::vector<float>(N, 9.f)); // garbage: must be overwritten
        for (auto& v : in) inP.push_back(v.data());
        for (auto& v : out) outP.push_back(v.data());
    }
    void run(Engine& e, bool nullInputs = false)
    {
        e.audioDeviceAboutToStart(nullptr);
        juce::AudioIODeviceCallbackContext ctx;
        e.audioDeviceIOCallbackWithContext(nullInputs ? nullptr : inP.data(), (int) inP.size(), outP.data(), (int) outP.size(), N, ctx);
    }
};
void fillSignal(std::vector<float>& v) { for (int i = 0; i < N; ++i) v[i] = std::sin(0.1234f * i) * 0.7f + 1e-7f * i; }
}

TEST_CASE("engine: mic channel appears bit-exact on both BlackHole channels, other outputs zero")
{
    Bufs b(2, 4); fillSignal(b.in[1]);
    Engine e; e.setRouting(1, { 2, 3 });
    b.run(e);
    CHECK(std::memcmp(b.out[2].data(), b.in[1].data(), N * sizeof(float)) == 0);
    CHECK(std::memcmp(b.out[3].data(), b.in[1].data(), N * sizeof(float)) == 0);
    for (int c : { 0, 1 }) for (float s : b.out[c]) REQUIRE(s == 0.f);
}
TEST_CASE("engine: routing via Routing struct")
{
    Bufs b(1, 2); fillSignal(b.in[0]);
    Engine e; e.setRouting(Routing { 0, { 0, 1 } });
    b.run(e);
    CHECK(b.out[0] == b.in[0]); CHECK(b.out[1] == b.in[0]);
}
TEST_CASE("engine: null input channel array -> silence on all outputs")
{
    Bufs b(1, 2); Engine e; e.setRouting(0, { 0, 1 });
    b.run(e, true);
    for (auto& o : b.out) for (float s : o) REQUIRE(s == 0.f);
}
TEST_CASE("engine: null individual input channel pointer -> silence")
{
    Bufs b(1, 2); fillSignal(b.in[0]); b.inP[0] = nullptr;
    Engine e; e.setRouting(0, { 0, 1 });
    b.run(e);
    for (auto& o : b.out) for (float s : o) REQUIRE(s == 0.f);
}
TEST_CASE("engine: out-of-range routing is safe and outputs are still zeroed")
{
    Bufs b(1, 2); fillSignal(b.in[0]);
    Engine e;
    SECTION("input index too large") { e.setRouting(5, { 0, 1 }); }
    SECTION("negative input index")  { e.setRouting(-1, { 0, 1 }); }
    b.run(e);
    for (auto& o : b.out) for (float s : o) REQUIRE(s == 0.f);
}
TEST_CASE("engine: out-of-range output indices ignored, valid ones still written")
{
    Bufs b(1, 2); fillSignal(b.in[0]);
    Engine e; e.setRouting(0, { 1, 7, -2 });
    b.run(e);
    CHECK(b.out[1] == b.in[0]);
    for (float s : b.out[0]) REQUIRE(s == 0.f);
}
TEST_CASE("engine: callback counter increments per callback")
{
    Bufs b(1, 2); Engine e; e.setRouting(0, { 0, 1 });
    CHECK(e.callbackCount() == 0);
    b.run(e); b.run(e);
    CHECK(e.callbackCount() == 2);
}
TEST_CASE("engine: no routing configured -> all outputs zero")
{
    Bufs b(1, 2); fillSignal(b.in[0]); Engine e; b.run(e);
    for (auto& o : b.out) for (float s : o) REQUIRE(s == 0.f);
}

TEST_CASE("[hardware] aggregate opens via AudioDeviceManager and Engine callbacks run", "[hardware]")
{
    auto bh = mac::findBlackHoleUid();
    auto mic = mac::findDefaultInputUid();
    if (bh.isEmpty() || mic.isEmpty()) SKIP("BlackHole or default input device missing");

    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::String err;
    auto agg = mac::AggregateDevice::create({ mic, bh, {} }, err);
    REQUIRE(agg != nullptr);

    juce::AudioDeviceManager dm;
    REQUIRE(openAggregate(dm, *agg, 48000.0, 64, err));
    REQUIRE(err.isEmpty());
    auto* dev = dm.getCurrentAudioDevice();
    REQUIRE(dev != nullptr);
    CHECK(dev->getCurrentSampleRate() == 48000.0);
    CHECK((dev->getCurrentBufferSizeSamples() == 64 || dev->getCurrentBufferSizeSamples() == 128));

    Engine e; e.setRouting(0, { 0, 1 });
    dm.addAudioCallback(&e);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    dm.removeAudioCallback(&e);
    CHECK(e.callbackCount() > 10);
    dm.closeAudioDevice();
}

TEST_CASE("queryLatency: unknown device gives zeros")
{
    auto l = mac::queryLatency("no-such-uid", true);
    CHECK(l.latency == 0); CHECK(l.safetyOffset == 0);
}
