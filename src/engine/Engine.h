#pragma once
#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_devices/juce_audio_devices.h>
#include <memory>
#include "engine/Chain.h"
#include "engine/Meter.h"
#include "engine/Routing.h"

namespace micchain
{
// Milestone-1 pass-through: one input channel copied to the routed output channels; all other outputs zeroed.
class Engine : public juce::AudioIODeviceCallback
{
public:
    // Call while the device is stopped (before addAudioCallback). Out-of-range indices are ignored safely in the callback.
    void setRouting(int inputChannel, std::vector<int> outputChannels);
    void setRouting(const Routing& r) { setRouting(r.inputChannel, r.outputChannels, r.monitorChannels); }
    // Monitor (headphones) outputs get processed signal x monitor gain; none = no monitor outputs written.
    void setRouting(int inputChannel, std::vector<int> outputChannels, std::vector<int> monitorChannels);
    // Linear gain, any thread, RT-safe; smoothed ~20 ms. Default 0 (muted). Never affects the sink (BlackHole by default) outputs.
    void setMonitorGain(float linear);
    // A/B compare, any thread, RT-safe, not persisted. true: sink + monitor carry the raw mic (~10 ms linear crossfade);
    // the chain keeps processing so switching back is instant and node bypass flags are untouched.
    void setRawCompare(bool on) { rawCompare.store(on); }
    bool isRawCompare() const { return rawCompare.load(); }
    // Mute, any thread, RT-safe. true: every output carries digital silence (~10 ms linear ramp); the chain keeps processing.
    // Already on when audio (re)starts: silent from the first sample.
    void setMuted(bool on) { muted.store(on); }
    bool isMuted() const { return muted.load(); }
    // Message thread. Remembers sr/maxBlock (also called by audioDeviceAboutToStart for a real device; defaults 48000/512).
    // Re-prepares the current chain; call while the device is stopped.
    void prepare(double sampleRate, int maxBlock);
    // Message thread. True while prepare() runs: plugin code may run a message loop in there, and the device must not be closed.
    bool isPreparing() const { return preparing; }
    // Message thread. True also while the chain is being changed or plugin code runs that a GarbageHold protects.
    bool isBusy() const { return preparing || holds > 0; }

    // Message thread. Engine prepares the chain itself (with the last prepare() values) before making it visible,
    // so any freshly built Chain may be passed. nullptr = pass-through. The audio thread crossfades (~5 ms, linear)
    // from the previous chain (or dry input) to this one. A chain with latency is silent at first: the previous chain
    // plays on alone until that has passed, unless nothing has played since prepare(). The old chain goes to a
    // fixed-capacity lock-free graveyard only after the crossfade completes or at the next prepare(), and is freed solely by collectGarbage() on the message thread.
    // Never fails: the graveyard is fixed-size, so publishChain first collects garbage; if the audio thread still
    // can't retire a chain (graveyard full, possible during a long GarbageHold) it keeps it and defers adopting new
    // chains until there is room.
    // A chain superseded before the audio thread adopted it is kept in a message-thread list, so nodes of the previous
    // chain stay valid until the next publishChain() or collectGarbage() made while no GarbageHold exists.
    void publishChain(std::unique_ptr<Chain> chain);
    void collectGarbage();            // message thread: frees retired chains; does nothing while a GarbageHold exists
    // Message thread, nestable. Frees what is already retired, then keeps every chain replaced during its lifetime alive.
    struct GarbageHold
    {
        explicit GarbageHold(Engine& en) : e(en) { e.collectGarbage(); ++e.holds; }
        ~GarbageHold() { --e.holds; }
        Engine& e;
        JUCE_DECLARE_NON_COPYABLE(GarbageHold)
    };
    int crossfadeSamples() const;     // round(0.005 * sampleRate)

    Engine();
    ~Engine() override; // device must be stopped; frees every chain

    long long callbackCount() const { return count.load(); }
    // Last-block levels, read from any thread (UI). input = mic block before the chain, invalid samples as 0; output = final block sent to the
    // sink (after chain + raw-compare mix, before monitor gain). audioDeviceStopped() resets both, and the node meters of
    // the chain in use, to 0.
    const Meter& inputMeter() const { return inMeter; }
    const Meter& outputMeter() const { return outMeter; }

    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(const float* const* in, int numIn, float* const* out, int numOut,
                                          int numSamples, const juce::AudioIODeviceCallbackContext&) override;
private:
    // Fixed-size atomics so setRouting is safe while the callback runs (no allocation/locks on the audio thread).
    static constexpr size_t maxOut = 32;
    std::atomic<int> inCh { -1 }, numOut { 0 }, numMon { 0 };
    std::array<std::atomic<int>, 2> monCh {};
    std::atomic<float> monGain { 0.f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> monSmooth; // audio thread only
    std::array<std::atomic<int>, maxOut> outCh {};
    std::atomic<bool> rawCompare { false };
    float rawMix = 0.f, rawStep = 1.f / 480.f; // audio thread: 0 = processed, 1 = raw
    std::atomic<bool> muted { false };
    // audio thread: 0 = silent, 1 = through; negative = nothing played since prepare(), so take the target at once
    float muteGain = -1.f;
    std::atomic<long long> count { 0 };
    Meter inMeter, outMeter; // updated on the audio thread (atomics only)

    static constexpr size_t graveyardSize = 64;
    // Ownership: a Chain* lives in exactly one of: pending (message->audio), current/fading/stuck (audio thread only),
    // graveyard (audio->message), superseded (message thread only). Hand-offs between threads are atomic exchanges,
    // so there is never a shared owner.
    std::vector<std::unique_ptr<Chain>> superseded; // message thread: chains the audio thread never adopted
    int holds = 0;                                  // message thread: number of GarbageHolds
    bool preparing = false;                         // message thread: prepare() is on the stack
    std::atomic<Chain*> pending { nullptr };
    std::array<std::atomic<Chain*>, graveyardSize> graveyard {};
    Chain* current = nullptr;   // audio thread
    Chain* fading = nullptr;    // audio thread: outgoing chain (nullptr = dry) while fadeActive
    Chain* stuck = nullptr;     // audio thread: retired chain waiting for a free graveyard slot; prepare() can set it too
    bool fadeActive = false;
    int fadePos = 0, xfade = 240;
    int waited = 0;             // audio thread: samples `current` has run before its crossfade; negative = there is no old sound, so no wait
    double sr = 48000.0;
    int maxBlock = 512;
    std::vector<float> mic, work, oldWork; // preallocated in prepare()

    bool retire(Chain* c) noexcept;   // audio thread, lock-free; false if graveyard full
    void endFade() noexcept;          // audio thread, or prepare(): the outgoing chain is done
    void prepareChain(Chain&);        // message thread: with the current sr / maxBlock, also if they change meanwhile
    void processChunk(const float* in, float* dst, int n) noexcept;
};
}
