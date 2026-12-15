#include "engine/Engine.h"
#include <algorithm>
#include <cstring>
namespace micchain
{
void Engine::setRouting(int inputChannel, std::vector<int> outputChannels)
{
    // Publish by shrinking to 0 first so the audio thread never reads a half-written list.
    numOut.store(0);
    const int n = (int) std::min<size_t>(outputChannels.size(), maxOut);
    for (int i = 0; i < n; ++i) outCh[(size_t) i].store(outputChannels[(size_t) i]);
    inCh.store(inputChannel);
    numOut.store(n);
}
void Engine::audioDeviceAboutToStart(juce::AudioIODevice*) {}
void Engine::audioDeviceStopped() {}
void Engine::audioDeviceIOCallbackWithContext(const float* const* in, int numIn, float* const* out, int numOut_,
                                              int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;
    count.fetch_add(1);
    for (int c = 0; c < numOut_; ++c)
        if (out[c] != nullptr) std::memset(out[c], 0, sizeof(float) * (size_t) numSamples);

    const int ic = inCh.load();
    if (in == nullptr || ic < 0 || ic >= numIn || in[ic] == nullptr) return;
    const int n = numOut.load();
    for (int i = 0; i < n; ++i)
    {
        const int oc = outCh[(size_t) i].load();
        if (oc >= 0 && oc < numOut_ && out[oc] != nullptr)
            std::memcpy(out[oc], in[ic], sizeof(float) * (size_t) numSamples);
    }
}
}
