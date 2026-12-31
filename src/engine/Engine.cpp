#include "engine/Engine.h"
#include "engine/Sanitise.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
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
void Engine::setRouting(int inputChannel, std::vector<int> outputChannels, std::vector<int> monitorChannels)
{
    numMon.store(0);
    const int m = (int) std::min<size_t>(monitorChannels.size(), monCh.size());
    for (int i = 0; i < m; ++i) monCh[(size_t) i].store(monitorChannels[(size_t) i]);
    numMon.store(m);
    setRouting(inputChannel, std::move(outputChannels));
}
// Last stop before the headphones: never above unity, and NaN mutes.
void Engine::setMonitorGain(float linear) { monGain.store(linear > 0.f ? std::min(linear, 1.f) : 0.f); }
Engine::Engine() { prepare(sr, maxBlock); }
Engine::~Engine()
{
    delete current; delete fading; delete stuck; delete pending.exchange(nullptr);
    for (auto& g : graveyard) delete g.exchange(nullptr);
}

void Engine::prepare(double sampleRate, int block)
{
    const juce::ScopedValueSetter<bool> busy(preparing, true);
    sr = sampleRate; maxBlock = std::max(1, block);
    xfade = std::max(1, (int) std::lround(0.005 * sr));
    mic.assign((size_t) maxBlock, 0.f);
    work.assign((size_t) maxBlock, 0.f);
    oldWork.assign((size_t) maxBlock, 0.f);
    rawStep = 1.f / (float) std::max(1, (int) std::lround(0.01 * sr));
    monSmooth.reset(sr, 0.02);
    monSmooth.setCurrentAndTargetValue(monGain.load());
    muteGain = -1.f; // read `muted` at the first block: it may still change until then
    const GarbageHold hold(*this); // a node's prepareToPlay() may run a message loop that replaces and collects its chain
    if (fading != nullptr) endFade(); // every chain starts empty again: the replaced one has no sound to fade from
    for (Chain* c : { current, pending.load() })
        if (c != nullptr) prepareChain(*c);
}
void Engine::prepareChain(Chain& c)
{
    // A node may run a message loop in which the audio device starts with other values: then prepare again with those.
    double rate; int block;
    do { rate = sr; block = maxBlock; c.prepare(rate, block); } while (rate != sr || block != maxBlock);
}
int Engine::crossfadeSamples() const { return xfade; }

bool Engine::retire(Chain* c) noexcept
{
    for (auto& g : graveyard)
    {
        Chain* expected = nullptr;
        if (g.compare_exchange_strong(expected, c)) return true;
    }
    return false;
}

void Engine::endFade() noexcept
{
    fadeActive = false;
    if (fading != nullptr && !retire(fading)) stuck = fading;
    fading = nullptr;
}

void Engine::collectGarbage()
{
    if (holds > 0) return;
    for (auto& g : graveyard) delete g.exchange(nullptr);
    const auto dead = std::exchange(superseded, {}); // moved out first: a node's destructor may run a message loop and get here again
}

void Engine::publishChain(std::unique_ptr<Chain> chain)
{
    collectGarbage();
    // nullptr -> empty chain (pass-through), since a null `pending` means "nothing new" to the audio thread.
    if (chain == nullptr) chain = std::make_unique<Chain>(std::vector<std::unique_ptr<NodeBase>> {});
    prepareChain(*chain);
    // A chain the audio thread never adopted is superseded; the exchange guarantees exactly one side owns it.
    // Keep it rather than free it: with audio stopped it is the chain the UI still points into until it is notified.
    if (Chain* old = pending.exchange(chain.release())) superseded.emplace_back(old);
}

void Engine::audioDeviceAboutToStart(juce::AudioIODevice* d)
{
    if (d != nullptr) prepare(d->getCurrentSampleRate(), d->getCurrentBufferSizeSamples());
}
void Engine::audioDeviceStopped()
{
    inMeter.clear(); outMeter.clear();
    // No block runs any more, so `current` is safe to read. Not `pending`: the message thread may be replacing it.
    if (current == nullptr) return;
    for (size_t i = 0; i < current->size(); ++i)
    {
        NodeBase& n = *current->node(i);
        n.inputMeter.clear(); n.outputMeter.clear(); n.gainReductionMeter.clear();
    }
}

// Lifetime proof: the audio thread dereferences only current/fading/stuck, which it took from `pending` via exchange
// (so nobody else holds them) and which are cleared *before/atomically with* being pushed to the graveyard (retire()).
// The message thread frees only pointers it exchanged out of a graveyard slot, i.e. chains the audio thread has
// already dropped. A chain is only retired after its crossfade or in prepare(), so it is no longer read by then either.
void Engine::processChunk(const float* in, float* dst, int n) noexcept
{
    std::memcpy(dst, in, sizeof(float) * (size_t) n);
    if (!fadeActive)
    {
        if (current != nullptr) current->process(dst, n);
        return;
    }
    std::memcpy(oldWork.data(), in, sizeof(float) * (size_t) n);
    if (fading != nullptr) fading->process(oldWork.data(), n);
    if (current != nullptr) current->process(dst, n);
    // The new chain only gives silence for its latency: the old one plays until then.
    const int wait = fadePos == 0 && waited >= 0 ? juce::jlimit(0, n, current->silentStart() - waited) : 0;
    waited += wait;
    std::copy_n(oldWork.begin(), wait, dst);
    for (int i = wait; i < n; ++i)
    {
        const float t = std::min(1.f, (float) (++fadePos) / (float) xfade);
        dst[i] = oldWork[(size_t) i] * (1.f - t) + dst[i] * t;
    }
    if (fadePos >= xfade) endFade();
}

void Engine::audioDeviceIOCallbackWithContext(const float* const* in, int numIn, float* const* out, int numOut_,
                                              int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;
    count.fetch_add(1);
    for (int c = 0; c < numOut_; ++c)
        if (out[c] != nullptr) std::memset(out[c], 0, sizeof(float) * (size_t) numSamples);

    if (stuck != nullptr && retire(stuck)) stuck = nullptr;
    // Adopt only between crossfades (no mid-fade click). `stuck` is only set when a fade ends, and no new fade
    // starts until it is cleared, so it can never be overwritten.
    if (!fadeActive && stuck == nullptr)
        if (Chain* p = pending.exchange(nullptr))
        {
            fading = current; current = p; fadeActive = true; fadePos = 0;
            waited = fading != nullptr && muteGain >= 0.f ? 0 : -1; // muteGain < 0: nothing played since prepare()
        }

    const int ic = inCh.load();
    if (in == nullptr || ic < 0 || ic >= numIn || in[ic] == nullptr) return;
    const int n = numOut.load();
    for (int start = 0; start < numSamples; start += maxBlock) // callbacks > maxBlock are chunked, never overrun scratch
    {
        const int len = std::min(maxBlock, numSamples - start);
        std::memcpy(mic.data(), in[ic] + start, sizeof(float) * (size_t) len);
        sanitise(mic.data(), len); // here, because not every path below goes through a chain
        inMeter.update(mic.data(), len);
        processChunk(mic.data(), work.data(), len);
        // Raw path has no chain latency, so with latent plugins the A/B switch also shifts timing.
        const float rawTarget = rawCompare.load() ? 1.f : 0.f;
        if (rawMix != rawTarget || rawTarget != 0.f)
            for (int i = 0; i < len; ++i)
            {
                rawMix = rawMix < rawTarget ? std::min(rawTarget, rawMix + rawStep) : std::max(rawTarget, rawMix - rawStep);
                work[(size_t) i] += (mic[(size_t) i] - work[(size_t) i]) * rawMix;
            }
        // Mute comes last, so it covers the raw mic too, and every output below.
        const float muteTarget = muted.load() ? 0.f : 1.f;
        if (muteGain < 0.f) muteGain = muteTarget;
        if (muteGain != 1.f || muteTarget != 1.f)
            for (int i = 0; i < len; ++i)
            {
                muteGain = muteGain < muteTarget ? std::min(muteTarget, muteGain + rawStep) : std::max(muteTarget, muteGain - rawStep);
                work[(size_t) i] = muteGain > 0.f ? work[(size_t) i] * muteGain : 0.f; // exact zeros, also for NaN/inf
            }
        outMeter.update(work.data(), len);
        for (int i = 0; i < n; ++i)
        {
            const int oc = outCh[(size_t) i].load();
            if (oc >= 0 && oc < numOut_ && out[oc] != nullptr)
                std::memcpy(out[oc] + start, work.data(), sizeof(float) * (size_t) len);
        }
        // Monitor: same processed signal x smoothed gain; the gain advances once per sample, shared by both channels.
        monSmooth.setTargetValue(monGain.load());
        const int nm = numMon.load();
        for (int i = 0; i < len; ++i)
        {
            const float g = monSmooth.getNextValue();
            for (int k = 0; k < nm; ++k)
            {
                const int oc = monCh[(size_t) k].load();
                if (oc >= 0 && oc < numOut_ && out[oc] != nullptr) out[oc][start + i] = work[(size_t) i] * g;
            }
        }
    }
}
}
