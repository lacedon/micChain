#pragma once
#include <atomic>
#include <juce_audio_processors/juce_audio_processors.h>
#include "Meter.h"

namespace micchain
{
// Mono-in/mono-out processor node. Subclasses pass their parameter layout to the ctor and implement
// processNode() (RT-safe, in place) and getTypeId().
class NodeBase : public juce::AudioProcessor
{
public:
    explicit NodeBase(juce::AudioProcessorValueTreeState::ParameterLayout layout);

    virtual juce::String getTypeId() const = 0; // stable id, e.g. "gate"

    virtual juce::ValueTree getStateTree() { return apvts.copyState(); }
    virtual bool setStateTree(const juce::ValueTree& t) { if (!t.hasType(apvts.state.getType())) return false; apvts.replaceState(t); return true; }

    virtual void setBypassed(bool b); // message thread. The sound crossfades to the new setting, see processBlock().
    bool isBypassed() const noexcept;

    // Message thread, before the first block: prepareToPlay() for mono and at most maxBlock samples per block, and the
    // crossfade below. The bypass applies from the first sample. After prepareToPlay() alone a bypass switches at once.
    void prepare(double sampleRate, int maxBlock);

    // Final: meter input -> processNode (unless bypassed) -> drop invalid samples -> meter output. Meters channel 0.
    // A bypass crossfades between input and output for 5 ms: the node runs that much longer when it is switched off. When
    // it is switched on, the input stays until the node's latency has passed, because it only gives silence until then.
    // The first block after a bypass calls reset() on the audio thread: a node that keeps audio between blocks (filter,
    // delay line) overrides it to forget it, without allocating or locking.
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) final;

    juce::AudioProcessorValueTreeState apvts;
    Meter inputMeter, outputMeter, gainReductionMeter;

    // AudioProcessor defaults
    const juce::String getName() const override;
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout&) const override; // mono in + mono out only
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 0; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

protected:
    virtual void processNode(juce::AudioBuffer<float>&) = 0;
    bool passedThrough = false; // set by processNode() when it cannot work yet and left the input as it is
    // Message thread. False: a node that was just switched off still runs for the crossfade. Always true without prepare().
    bool missedAudio() const noexcept { return stale.load() || fadeLength == 0; }

private:
    void crossfade(float* x, int n, bool on) noexcept;

    std::atomic<bool> bypassed { false };
    std::atomic<bool> stale { false }; // the node missed audio while bypassed
    // Audio thread only, or prepare().
    std::vector<float> dry;           // the block's input, during the crossfade
    int fadeLength = 0, faded = 0;    // samples; faded: 0 = only the input is heard, fadeLength = only the node
    int warmUp = 0;                   // samples since the node started, up to its latency
};
}
