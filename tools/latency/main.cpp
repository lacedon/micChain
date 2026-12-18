// micchain_latency: measures mic -> Engine -> BlackHole delay and compares it with the computed figure.
//
// Method: the real path runs in-process (private aggregate = mic + BlackHole, Engine, same as the app).
// A short click is played on the default output (speakers); the mic hears it, Engine copies it to BlackHole,
// and BlackHole loops it back to its input, which is also an input of the same aggregate. So the mic channel
// and the BlackHole-return channel are captured in one callback on ONE sample clock; the delay between their
// onsets is mic-in -> BlackHole-out -> BlackHole-in. The speaker->mic acoustic delay cancels out.
// Limitation: the BlackHole *input* side (one buffer + its latency/safety offset) is part of the measurement but
// not of the real path, so the result slightly OVERestimates; "computed (loop)" adds that for comparison.
// Needs mic permission for the terminal and audible-enough click at the mic; no click detected => trial skipped.
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>
#include <juce_audio_devices/juce_audio_devices.h>
#include "engine/DeviceSetup.h"
#include "engine/Engine.h"
#include "engine/Latency.h"
#include "engine/Onset.h"
#include "engine/Routing.h"
using namespace micchain;

namespace
{
constexpr int kTrials = 10, kNoise = 4800, kCap = 48000 * 2;

// Wraps Engine (untouched) and records the mic and BlackHole-return channels into preallocated buffers.
struct Recorder : juce::AudioIODeviceCallback
{
    Engine& engine; int micCh, sinkCh;
    std::vector<float> mic = std::vector<float>(kCap), bh = std::vector<float>(kCap);
    std::atomic<int> pos { 0 }; std::atomic<bool> armed { false };
    Recorder(Engine& e, int m, int b) : engine(e), micCh(m), sinkCh(b) {}
    void audioDeviceAboutToStart(juce::AudioIODevice* d) override { engine.audioDeviceAboutToStart(d); }
    void audioDeviceStopped() override { engine.audioDeviceStopped(); }
    void audioDeviceIOCallbackWithContext(const float* const* in, int nIn, float* const* out, int nOut, int n,
                                          const juce::AudioIODeviceCallbackContext& ctx) override
    {
        engine.audioDeviceIOCallbackWithContext(in, nIn, out, nOut, n, ctx);
        const int p = pos.load();
        if (!armed.load() || in == nullptr || micCh >= nIn || sinkCh >= nIn || p + n > kCap) return;
        std::copy(in[micCh], in[micCh] + n, mic.begin() + p);
        std::copy(in[sinkCh], in[sinkCh] + n, bh.begin() + p);
        pos.store(p + n);
    }
};

// Plays a ~6 ms 3 kHz burst when triggered.
struct Clicker : juce::AudioIODeviceCallback
{
    std::atomic<bool> fire { false }; double sr = 48000; int t = -1, len = 0;
    void audioDeviceAboutToStart(juce::AudioIODevice* d) override { sr = d->getCurrentSampleRate(); len = (int) (0.006 * sr); }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out, int nOut, int n,
                                          const juce::AudioIODeviceCallbackContext&) override
    {
        if (fire.exchange(false)) t = 0;
        for (int i = 0; i < n; ++i, t = (t >= 0 && t + 1 < len) ? t + 1 : -1)
        {
            const float v = t < 0 ? 0.f : 0.6f * std::sin(juce::MathConstants<float>::twoPi * 3000.f * (float) t / (float) sr);
            for (int c = 0; c < nOut; ++c) if (out[c] != nullptr) out[c][i] = v;
        }
    }
};
int fail(const juce::String& m) { std::printf("ERROR: %s\n", m.toRawUTF8()); return 2; }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    const auto micUid = mac::findDefaultInputUid(), sinkUid = mac::findBlackHoleUid();
    if (micUid.isEmpty() || sinkUid.isEmpty() || micUid == sinkUid) return fail("need a real default mic and BlackHole");

    juce::String err;
    auto agg = mac::AggregateDevice::create({ micUid, sinkUid, {} }, err);
    if (!agg) return fail(err);
    juce::AudioDeviceManager dm, outDm;
    if (!openAggregate(dm, *agg, 48000.0, 64, err)) return fail(err);

    int micIn = 0, micOut = 0, sinkOut = 0, sinkIn = 0;
    for (auto& d : mac::listDevices())
    {
        if (d.uid == micUid) { micIn = d.numInputChannels; micOut = d.numOutputChannels; }
        if (d.uid == sinkUid) { sinkOut = d.numOutputChannels; sinkIn = d.numInputChannels; }
    }
    auto* dev = dm.getCurrentAudioDevice();
    const auto routing = computeRouting(micIn, micOut, sinkOut);
    const int sinkCh = micIn; // aggregate inputs: mic channels, then BlackHole's
    if (routing.inputChannel < 0 || routing.outputChannels.empty() || sinkIn < 1
        || routing.outputChannels.back() >= dev->getActiveOutputChannels().countNumberOfSetBits()
        || sinkCh >= dev->getActiveInputChannels().countNumberOfSetBits())
        return fail("channel layout does not fit the opened aggregate");

    Engine engine; engine.setRouting(routing);
    Recorder rec(engine, routing.inputChannel, sinkCh);
    dm.addAudioCallback(&rec);

    Clicker clicker;
    err = outDm.initialiseWithDefaultDevices(0, 2);
    if (err.isNotEmpty()) return fail("default output: " + err);
    outDm.addAudioCallback(&clicker);

    const double sr = dev->getCurrentSampleRate();
    LatencyInputs l; l.sampleRate = sr; l.bufferSize = dev->getCurrentBufferSizeSamples();
    auto in = mac::queryLatency(micUid, true), out = mac::queryLatency(sinkUid, false), sinkInLat = mac::queryLatency(sinkUid, true);
    l.inputDeviceLatency = in.latency; l.inputSafetyOffset = in.safetyOffset;
    l.outputDeviceLatency = out.latency; l.outputSafetyOffset = out.safetyOffset;
    LatencyInputs loop = l; // + BlackHole input side, which this loopback also traverses
    loop.outputDeviceLatency += sinkInLat.latency + l.bufferSize; loop.outputSafetyOffset += sinkInLat.safetyOffset;

    std::printf("aggregate: %.0f Hz, buffer %d, mic ch %d, BlackHole return ch %d\n", sr, l.bufferSize, routing.inputChannel, sinkCh);
    std::vector<double> ms; int silent = 0;
    for (int k = 0; k < kTrials; ++k)
    {
        rec.pos = 0; rec.armed = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        clicker.fire = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(900));
        rec.armed = false;
        const int n = rec.pos.load();
        if (n < kNoise * 2) { std::printf("trial %2d: not enough audio recorded\n", k + 1); continue; }
        const float thr = onsetThreshold(rec.mic.data(), kNoise, 6.f, 0.005f);
        const int a = findOnset(rec.mic.data(), n, thr, kNoise), b = findOnset(rec.bh.data(), n, thr, kNoise);
        if (a < 0) { ++silent; std::printf("trial %2d: no click heard by mic (thr %.4f, mic peak %.4f)\n", k + 1, thr, onsetThreshold(rec.mic.data() + kNoise, n - kNoise, 1.f, 0.f)); continue; }
        if (b < 0) { std::printf("trial %2d: click not seen on BlackHole return\n", k + 1); continue; }
        ms.push_back(onsetDelayMs(a, b, sr));
        std::printf("trial %2d: %.2f ms (mic@%d bh@%d thr %.3f)\n", k + 1, ms.back(), a, b, thr);
    }
    dm.removeAudioCallback(&rec); outDm.removeAudioCallback(&clicker);
    dm.closeAudioDevice(); outDm.closeAudioDevice(); agg.reset();

    std::printf("computed (app figure, mic->BlackHole out): %.2f ms\ncomputed (loop, incl. BlackHole input side): %.2f ms\n", l.totalMs(), loop.totalMs());
    if (ms.empty()) { std::printf("RESULT: no valid measurements%s\n", silent ? " (mic heard no click: check mic permission/volume)" : ""); return 2; }
    std::sort(ms.begin(), ms.end());
    const double med = ms[ms.size() / 2];
    std::printf("measured (loop, upper bound): min %.2f  median %.2f  max %.2f ms over %zu/%d trials\n", ms.front(), med, ms.back(), ms.size(), kTrials);
    const bool pass = med < 10.0;
    std::printf("%s: median %.2f ms vs 10 ms target\n", pass ? "PASS" : "FAIL", med);
    return pass ? 0 : 1;
}
