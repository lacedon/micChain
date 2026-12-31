#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <functional>
#include <limits>
#include <cmath>
#include <cstring>
#include <atomic>
#include <thread>
#include <chrono>
#include <CoreAudio/CoreAudio.h>
#include "engine/Engine.h"
#include "engine/DeviceSetup.h"
#include "AllocHook.h"
#include "ChainHarness.h"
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
    Engine e; e.setRouting(1, { 2, 3 }); e.prepare(48000.0, 48); // the callback is split into two chunks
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

namespace
{
// in: 1 channel DC 0.5; out: 0,1 = BlackHole, 2,3 = monitor. Chain doubles the signal so "processed" != raw input.
struct MonRig
{
    Bufs b { 1, 4 }; Engine e;
    MonRig() { std::fill(b.in[0].begin(), b.in[0].end(), 0.5f); e.setRouting(0, { 0, 1 }, { 2, 3 }); e.publishChain(test::gains({ 2.f })); }
    void blocks(int n) { for (int i = 0; i < n; ++i) b.run(e); }
};
}
TEST_CASE("engine: monitor is muted by default (exact zeros) while BlackHole carries the processed signal")
{
    MonRig r; r.blocks(20);
    for (int c : { 2, 3 }) for (float s : r.b.out[c]) REQUIRE(s == 0.f);
    for (int c : { 0, 1 }) for (float s : r.b.out[c]) REQUIRE(s == Catch::Approx(1.f));
}
TEST_CASE("engine: monitor channels = processed signal x gain after the ramp; BlackHole unchanged")
{
    MonRig r; r.blocks(20);
    r.e.setMonitorGain(0.25f);
    r.blocks(60); // 3840 samples >> 20 ms
    for (int c : { 2, 3 }) for (float s : r.b.out[c]) REQUIRE(s == Catch::Approx(0.25f).margin(1e-5));
    for (int c : { 0, 1 }) for (float s : r.b.out[c]) REQUIRE(s == Catch::Approx(1.f));
}
TEST_CASE("engine: monitor gain is smoothed, not a step")
{
    MonRig r; r.blocks(20);
    r.e.setMonitorGain(1.f);
    r.b.run(r.e);
    CHECK(r.b.out[2][0] < 0.5f);                 // first sample far below the target (1.0)
    CHECK(r.b.out[2][N - 1] > r.b.out[2][0]);    // rising
    CHECK(r.b.out[2][N - 1] < 1.f);              // 64 samples (1.3 ms) are nowhere near the target of 1.0
    r.blocks(60);
    CHECK(r.b.out[2][N - 1] == Catch::Approx(1.f).margin(1e-5));
}
TEST_CASE("engine: BlackHole channels are identical whatever the monitor gain")
{
    MonRig a, b; a.e.setMonitorGain(0.f); b.e.setMonitorGain(3.f);
    a.blocks(10); b.blocks(10); // past the 5 ms chain crossfade
    for (int i = 0; i < 40; ++i)
    {
        a.blocks(1); b.blocks(1);
        for (int c : { 0, 1 }) REQUIRE(a.b.out[c] == b.b.out[c]);
        REQUIRE(a.b.out[0][N - 1] == Catch::Approx(1.f)); // not vacuous: BlackHole really carries the processed signal
    }
}
TEST_CASE("engine: routing without monitor channels leaves those outputs silent even with gain set")
{
    Bufs b(1, 4); std::fill(b.in[0].begin(), b.in[0].end(), 0.5f);
    Engine e; e.setRouting(0, { 0, 1 }, {}); e.setMonitorGain(1.f);
    for (int i = 0; i < 40; ++i) b.run(e);
    for (int c : { 2, 3 }) for (float s : b.out[c]) REQUIRE(s == 0.f);
    CHECK(b.out[0] == b.in[0]);
}
TEST_CASE("engine: Routing struct with monitor channels is honoured; mono monitor writes one channel")
{
    Bufs b(1, 4); std::fill(b.in[0].begin(), b.in[0].end(), 0.5f);
    Engine e; e.setRouting(computeRouting(1, 0, 2, 1)); e.setMonitorGain(1.f);
    for (int i = 0; i < 40; ++i) b.run(e);
    for (float s : b.out[2]) REQUIRE(s == Catch::Approx(0.5f).margin(1e-5));
    for (float s : b.out[3]) REQUIRE(s == 0.f);
}
TEST_CASE("engine: monitor path makes no allocations (incl. gain changes while running)")
{
    MonRig r; r.blocks(5);
    allochook::NoAlloc g;
    r.e.setMonitorGain(0.5f); r.blocks(5);
    r.e.setMonitorGain(0.f); r.blocks(5);
    CHECK(g.count() == 0);
    r.e.setMonitorGain(1.f); r.blocks(80);
    CHECK(g.count() == 0);
    CHECK(r.b.out[2][0] == Catch::Approx(1.f).margin(1e-5)); // actually produced monitor audio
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

TEST_CASE("isBluetooth: BlackHole and unknown uids are not Bluetooth")
{
    CHECK_FALSE(mac::isBluetooth("no-such-uid"));
    CHECK_FALSE(mac::isBluetooth(""));
    auto bh = mac::findBlackHoleUid();
    if (bh.isNotEmpty()) CHECK_FALSE(mac::isBluetooth(bh));
}

// ---- A/B raw compare ----
TEST_CASE("engine: raw compare is off by default and outputs the processed signal")
{
    MonRig r; CHECK_FALSE(r.e.isRawCompare());
    r.blocks(12);
    CHECK(r.b.out[0][N - 1] == Catch::Approx(1.f));
}
TEST_CASE("engine: raw compare -> output == input after the fade, switching back restores processed; node bypass untouched")
{
    MonRig r;
    auto chain = test::gains({ 2.f });
    auto* node = chain->node(0);
    r.e.publishChain(std::move(chain));
    r.blocks(12);
    CHECK_FALSE(node->isBypassed());
    r.e.setRawCompare(true);
    CHECK(r.e.isRawCompare());
    r.blocks(12);
    for (int i = 0; i < N; ++i) { CHECK(r.b.out[0][i] == 0.5f); CHECK(r.b.out[1][i] == 0.5f); }
    CHECK_FALSE(node->isBypassed());
    r.e.setRawCompare(false);
    r.blocks(12);
    for (int i = 0; i < N; ++i) CHECK(r.b.out[0][i] == Catch::Approx(1.f));
}
TEST_CASE("engine: raw compare fades monotonically over ~10 ms, no jumps")
{
    MonRig r; r.blocks(12);
    r.e.setRawCompare(true);
    std::vector<float> y;
    for (int b = 0; b < 10; ++b) { r.b.run(r.e); y.insert(y.end(), r.b.out[0].begin(), r.b.out[0].end()); }
    float maxStep = 0.f;
    for (size_t i = 1; i < y.size(); ++i) { CHECK(y[i] <= y[i - 1] + 1e-6f); maxStep = std::max(maxStep, y[i - 1] - y[i]); }
    CHECK(maxStep < 0.5f / 400.f); // 0.5 swing over ~480 samples
    CHECK(y[0] > 0.99f);
    CHECK(y[N * 10 - 1] == Catch::Approx(0.5f));
    CHECK(y[400] > 0.5f + 1e-4f); // still fading well into the ramp
}
TEST_CASE("engine: monitor follows raw compare")
{
    MonRig r; r.e.setMonitorGain(1.f); r.blocks(40);
    CHECK(r.b.out[2][N - 1] == Catch::Approx(1.f));
    r.e.setRawCompare(true); r.blocks(40);
    CHECK(r.b.out[2][N - 1] == Catch::Approx(0.5f));
    CHECK(r.b.out[3][N - 1] == Catch::Approx(0.5f));
}
TEST_CASE("engine: toggling raw compare makes no allocations")
{
    MonRig r; r.e.setMonitorGain(1.f); r.blocks(12);
    allochook::NoAlloc g;
    for (int i = 0; i < 6; ++i) { r.e.setRawCompare(i % 2 == 0); r.blocks(12); }
    CHECK(g.count() == 0);
}

TEST_CASE("engine: monitor gain can never exceed unity, and an invalid gain mutes (#37)")
{
    const float gain = GENERATE(3.f, 1e15f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), -2.f);
    CAPTURE(gain);
    MonRig r; r.e.setMonitorGain(gain); r.blocks(80);
    CHECK(r.b.out[2][N - 1] == Catch::Approx(gain > 0.f ? 1.f : 0.f));
    r.e.setMonitorGain(0.5f); r.blocks(80); // the ramp is not stuck
    CHECK(r.b.out[2][N - 1] == Catch::Approx(0.5f));
}

namespace
{
// Appends `blocks` blocks of sink channel 0.
std::vector<float> sinkOver(MonRig& r, int blocks)
{
    std::vector<float> y;
    for (int b = 0; b < blocks; ++b) { r.b.run(r.e); y.insert(y.end(), r.b.out[0].begin(), r.b.out[0].end()); }
    return y;
}
}

TEST_CASE("engine: mute silences sink and monitor with exact zeros, unmute restores (#20)")
{
    MonRig r; r.e.setMonitorGain(1.f); r.blocks(40);
    CHECK_FALSE(r.e.isMuted());
    r.e.setMuted(true);
    CHECK(r.e.isMuted());
    r.blocks(12);
    for (auto& o : r.b.out) for (float s : o) REQUIRE(s == 0.f);
    CHECK(r.e.outputMeter().peak.load() == 0.f);
    CHECK(r.e.inputMeter().peak.load() > 0.f);
    r.e.setMuted(false);
    r.blocks(12);
    for (auto& o : r.b.out) CHECK(o[N - 1] == Catch::Approx(1.f));
}

TEST_CASE("engine: mute and unmute ramp over ~10 ms without a jump (#20)")
{
    MonRig r; r.blocks(12);
    for (const bool on : { true, false })
    {
        CAPTURE(on);
        const float start = r.b.out[0][N - 1];
        r.e.setMuted(on);
        const auto y = sinkOver(r, 10);
        float maxStep = 0.f, prev = start;
        for (float s : y) { maxStep = std::max(maxStep, std::abs(s - prev)); prev = s; }
        CHECK(maxStep > 0.f);
        CHECK(maxStep < 1.f / 400.f); // 1.0 swing over ~480 samples
        CHECK(std::abs(y[240] - 0.5f) < 0.05f); // half way after 5 ms
        CHECK(y.back() == (on ? 0.f : 1.f));
    }
}

TEST_CASE("engine: muted when audio starts -> exact zeros from the first sample (#20)")
{
    Bufs b(1, 4); std::fill(b.in[0].begin(), b.in[0].end(), 0.5f);
    Engine e; e.setRouting(0, { 0, 1 }, { 2, 3 }); e.setMonitorGain(1.f);
    const auto allZero = [&b] { for (auto& o : b.out) for (float s : o) if (s != 0.f) return false; return true; };

    SECTION("muted before the device starts") { e.setMuted(true); e.prepare(48000.0, N); }
    SECTION("muted after the device was prepared, before its first block") { e.prepare(48000.0, N); e.setMuted(true); }
    SECTION("muted while audio is stopped, then restarted")
    {
        e.prepare(48000.0, N); b.run(e);
        CHECK_FALSE(allZero());
        e.audioDeviceStopped(); e.setMuted(true); e.prepare(96000.0, N);
    }
    SECTION("restarted while the mute ramp is running")
    {
        e.prepare(48000.0, N); b.run(e);
        e.setMuted(true); b.run(e); // 64 of ~480 samples
        CHECK_FALSE(allZero());
        e.audioDeviceStopped(); e.prepare(48000.0, N);
    }
    b.run(e);
    CHECK(allZero());
}

TEST_CASE("engine: unmuting while audio is stopped starts at full level (#20)")
{
    Bufs b(1, 2); std::fill(b.in[0].begin(), b.in[0].end(), 0.5f);
    Engine e; e.setRouting(0, { 0, 1 });
    e.setMuted(true); e.prepare(48000.0, N); b.run(e);
    e.audioDeviceStopped(); e.setMuted(false); e.prepare(48000.0, N); b.run(e);
    CHECK(b.out[0] == b.in[0]);
}

TEST_CASE("engine: mute wins over raw compare and an invalid sample (#20)")
{
    MonRig r; r.e.setMonitorGain(1.f); r.blocks(12);
    r.e.setRawCompare(true);
    r.e.setMuted(true);
    r.blocks(12);
    r.b.in[0][7] = std::numeric_limits<float>::quiet_NaN();
    r.b.in[0][9] = std::numeric_limits<float>::infinity();
    r.blocks(1);
    for (auto& o : r.b.out) for (float s : o) REQUIRE(s == 0.f);
}

TEST_CASE("engine: toggling mute makes no allocations (#20)")
{
    MonRig r; r.e.setMonitorGain(1.f); r.blocks(12);
    allochook::NoAlloc g;
    for (int i = 0; i < 6; ++i) { r.e.setMuted(i % 2 == 0); r.blocks(12); }
    CHECK(g.count() == 0);
}

TEST_CASE("engine: mute can be toggled from another thread while audio runs (#20)")
{
    MonRig r; r.e.setMonitorGain(1.f); r.blocks(12);
    std::atomic<bool> stop { false };
    std::thread ui([&] { for (bool on = true; !stop.load(); on = !on) r.e.setMuted(on); });
    juce::AudioIODeviceCallbackContext ctx;
    float lowest = 1.f, highest = 0.f;
    for (int b = 0; b < 2000; ++b)
    {
        r.e.audioDeviceIOCallbackWithContext(r.b.inP.data(), (int) r.b.inP.size(), r.b.outP.data(), (int) r.b.outP.size(), N, ctx);
        for (float s : r.b.out[0]) { lowest = std::min(lowest, s); highest = std::max(highest, s); }
    }
    stop = true; ui.join();
    CHECK(lowest >= 0.f);  // between silence and the processed level, never outside
    CHECK(highest <= 1.f);
}

TEST_CASE("engine: an invalid microphone sample acts as one silent sample on every path (#143)")
{
    struct Mic // unlike MonRig, starts without a chain
    {
        Bufs b { 1, 4 }; Engine e;
        explicit Mic(int maxBlock)
        {
            std::fill(b.in[0].begin(), b.in[0].end(), 0.5f);
            e.setRouting(0, { 0, 1 }, { 2, 3 }); e.setMonitorGain(1.f); e.prepare(48000.0, maxBlock);
        }
        void blocks(int n) { for (int i = 0; i < n; ++i) b.run(e); }
    };
    const auto bypassed = [] { auto c = test::gains({ 2.f }); c->node(0)->setBypassed(true); return c; };
    struct Path { const char* name; std::function<void(Mic&)> start; };
    const std::vector<Path> paths {
        { "no chain", [](Mic&) {} },
        { "first chain fades in", [](Mic& r) { r.e.publishChain(test::gains({ 2.f })); } },
        { "empty chain", [](Mic& r) { r.e.publishChain(nullptr); r.blocks(6); } },
        { "all nodes bypassed", [&](Mic& r) { r.e.publishChain(bypassed()); r.blocks(6); } },
        { "chain to chain", [](Mic& r) { r.e.publishChain(test::gains({ 2.f })); r.blocks(6); r.e.publishChain(test::gains({ 3.f })); } },
        { "old chain plays until the new one has sound", [](Mic& r) { r.e.publishChain(test::gains({ 2.f })); r.blocks(6); r.e.publishChain(test::chainOf(std::make_unique<test::LateNode>(200))); } },
        { "processing off", [](Mic& r) { r.e.publishChain(test::gains({ 2.f })); r.e.setRawCompare(true); r.blocks(12); } },
        { "processing fades off", [](Mic& r) { r.e.publishChain(test::gains({ 2.f })); r.blocks(6); r.e.setRawCompare(true); } },
        { "processing fades on", [](Mic& r) { r.e.publishChain(test::gains({ 2.f })); r.e.setRawCompare(true); r.blocks(12); r.e.setRawCompare(false); } },
        { "mute fades in", [](Mic& r) { r.blocks(1); r.e.setMuted(true); } },
    };
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    for (auto& path : paths)
        for (int maxBlock : { N, 48 }) // 48: the callback is split into two chunks
            for (float bad : { nan, inf, -inf, 1e30f, 2e5f })
            {
                Mic a(maxBlock), b(maxBlock);
                path.start(a); path.start(b);
                for (int i = 1; i < N; i += 2) { a.b.in[0][(size_t) i] = bad; b.b.in[0][(size_t) i] = 0.f; } // includes the last sample of each chunk and of the fade, where little of it is left
                bool outputs = true, outMeter = true, inMeter = true;
                for (int i = 0; i < 12; ++i)
                {
                    a.blocks(1); b.blocks(1);
                    outputs = outputs && a.b.out == b.b.out;
                    outMeter = outMeter && a.e.outputMeter().peak.load() == b.e.outputMeter().peak.load() && a.e.outputMeter().rms.load() == b.e.outputMeter().rms.load();
                    inMeter = inMeter && a.e.inputMeter().peak.load() == b.e.inputMeter().peak.load() && a.e.inputMeter().rms.load() == b.e.inputMeter().rms.load();
                }
                INFO(path.name << ", " << bad << ", maxBlock " << maxBlock);
                CHECK(outputs); CHECK(outMeter); CHECK(inMeter);
            }
}
