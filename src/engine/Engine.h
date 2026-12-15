#pragma once
#include <array>
#include <atomic>
#include <vector>
#include <juce_audio_devices/juce_audio_devices.h>
#include "engine/Routing.h"

namespace micchain
{
// Milestone-1 pass-through: one input channel copied to the routed output channels; all other outputs zeroed.
class Engine : public juce::AudioIODeviceCallback
{
public:
    // Call while the device is stopped (before addAudioCallback). Out-of-range indices are ignored safely in the callback.
    void setRouting(int inputChannel, std::vector<int> outputChannels);
    void setRouting(const Routing& r) { setRouting(r.inputChannel, r.outputChannels); }
    long long callbackCount() const { return count.load(); }

    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(const float* const* in, int numIn, float* const* out, int numOut,
                                          int numSamples, const juce::AudioIODeviceCallbackContext&) override;
private:
    // Fixed-size atomics so setRouting is safe while the callback runs (no allocation/locks on the audio thread).
    static constexpr size_t maxOut = 32;
    std::atomic<int> inCh { -1 }, numOut { 0 };
    std::array<std::atomic<int>, maxOut> outCh {};
    std::atomic<long long> count { 0 };
};
}
