#include "GateNode.h"
#include "ParamUnits.h"
namespace micchain
{
static float param(juce::AudioProcessorValueTreeState& a, const char* id) { return a.getRawParameterValue(id)->load(); }

static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    using P = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<P>(juce::ParameterID { "threshold", 1 }, "Threshold", R(-80.f, 0.f), -50.f, units("dB")));
    l.add(std::make_unique<P>(juce::ParameterID { "range", 1 }, "Range", R(0.f, 80.f), 40.f, units("dB")));
    l.add(std::make_unique<P>(juce::ParameterID { "attack", 1 }, "Attack", R(0.1f, 50.f), 1.f, units("ms")));
    l.add(std::make_unique<P>(juce::ParameterID { "hold", 1 }, "Hold", R(0.f, 500.f), 50.f, units("ms")));
    l.add(std::make_unique<P>(juce::ParameterID { "release", 1 }, "Release", R(5.f, 1000.f), 100.f, units("ms")));
    l.add(std::make_unique<P>(juce::ParameterID { "hysteresis", 1 }, "Hysteresis", R(0.f, 12.f), 4.f, units("dB")));
    return l;
}

GateNode::GateNode() : NodeBase(layout()) {}

void GateNode::prepareToPlay(double sr, int)
{
    sampleRate = sr;
    sidechainHpf.coefficients = juce::dsp::IIR::Coefficients<float>::makeHighPass(sr, 80.0); // Q = 1/sqrt2
    sidechainHpf.reset();
    envDecay = std::exp(-1.f / (0.005f * (float) sr)); // 5 ms peak-detector fall
    envelope = 0.f;
    open = false;
    holdLeft = 0;
    gainDb = -param(apvts, "range");
}

void GateNode::processNode(juce::AudioBuffer<float>& b)
{
    const float openAt = param(apvts, "threshold"), closeAt = openAt - param(apvts, "hysteresis");
    const float range = param(apvts, "range");
    const float msToSamples = (float) sampleRate * 0.001f;
    const int holdSamples = (int) (param(apvts, "hold") * msToSamples);
    // dB per sample; the floor keeps the gain able to move when range is ~0
    const float perDb = std::max(range, 1.f);
    const float attackStep = perDb / (param(apvts, "attack") * msToSamples);
    const float releaseStep = perDb / (param(apvts, "release") * msToSamples);

    auto* x = b.getWritePointer(0);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        envelope = std::max(std::abs(sidechainHpf.processSample(x[i])), envelope * envDecay);
        const float levelDb = juce::Decibels::gainToDecibels(envelope, -200.f);

        if (levelDb >= openAt)
            open = true, holdLeft = holdSamples;
        else if (open && levelDb >= closeAt)
            holdLeft = holdSamples;
        else if (open && holdLeft-- <= 0)
            open = false;

        const float target = open ? 0.f : -range;
        if (gainDb < target) gainDb = std::min(gainDb + attackStep, target);
        else gainDb = std::max(gainDb - releaseStep, target);

        x[i] *= juce::Decibels::decibelsToGain(gainDb, -200.f);
    }
    gainReductionMeter.gainReduction.store(-gainDb);
}
}
