#include "GainNode.h"
#include "ParamUnits.h"
namespace micchain
{
static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "gain", 1 }, "Gain",
                                                      juce::NormalisableRange<float>(-24.f, 24.f), 0.f, units("dB")));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "invert", 1 }, "Invert", false));
    return l;
}
GainNode::GainNode() : NodeBase(layout()) {}
// Signed linear target: invert is folded into the smoothed gain (ramps through zero, so no click).
static float target(juce::AudioProcessorValueTreeState& a)
{
    const float g = juce::Decibels::decibelsToGain(a.getRawParameterValue("gain")->load());
    return a.getRawParameterValue("invert")->load() > 0.5f ? -g : g;
}
void GainNode::prepareToPlay(double sr, int)
{
    smoothed.reset(sr, 0.02);
    smoothed.setCurrentAndTargetValue(target(apvts));
}
void GainNode::processNode(juce::AudioBuffer<float>& b)
{
    smoothed.setTargetValue(target(apvts));
    const int n = b.getNumSamples(), ch = b.getNumChannels();
    for (int i = 0; i < n; ++i)
    {
        const float g = smoothed.getNextValue();
        for (int c = 0; c < ch; ++c) b.getWritePointer(c)[i] *= g;
    }
}
}
