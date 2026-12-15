#pragma once
#include "engine/NodeBase.h"

namespace micchain
{
// Params: "gain" dB -24..+24 (default 0), "invert" bool (default false). Gain is smoothed (~20 ms).
class GainNode : public NodeBase
{
public:
    GainNode();
    juce::String getTypeId() const override { return "gain"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;

protected:
    void processNode(juce::AudioBuffer<float>&) override;

private:
    juce::SmoothedValue<float> smoothed;
};
}
