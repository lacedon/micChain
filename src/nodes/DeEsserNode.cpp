#include "DeEsserNode.h"
#include "ParamUnits.h"
#include "engine/Sanitise.h"
namespace micchain
{
static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    using P = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<P>(juce::ParameterID { "frequency", 1 }, "Frequency", R(4000.f, 10000.f), 6300.f, units("Hz")));
    l.add(std::make_unique<P>(juce::ParameterID { "threshold", 1 }, "Threshold", R(-60.f, 0.f), -35.f, units("dB")));
    l.add(std::make_unique<P>(juce::ParameterID { "range", 1 }, "Range", R(0.f, 24.f), 6.f, units("dB")));
    return l;
}

DeEsserNode::DeEsserNode()
    : NodeBase(layout()),
      frequencyParam(apvts.getRawParameterValue("frequency")),
      thresholdParam(apvts.getRawParameterValue("threshold")),
      rangeParam(apvts.getRawParameterValue("range"))
{
    prepareToPlay(sampleRate, 0);
}

void DeEsserNode::prepareToPlay(double sr, int)
{
    sampleRate = sr;
    frequency.reset(sr, 0.02);
    reset();
}

void DeEsserNode::reset()
{
    s1 = s2 = envelope = grDb = 0.0;
    frequency.setCurrentAndTargetValue(frequencyParam->load());
    setFrequency(frequency.getCurrentValue());
}

// RBJ band-pass with 0 dB peak, Q = 2. Audio thread: no allocation (juce::dsp::IIR::Coefficients::make* would).
void DeEsserNode::setFrequency(double hz) noexcept
{
    const double w0 = juce::MathConstants<double>::twoPi * std::min(hz, 0.49 * sampleRate) / sampleRate;
    const double alpha = std::sin(w0) / (2.0 * 2.0), a0 = 1.0 + alpha;
    b0 = alpha / a0;
    a1 = -2.0 * std::cos(w0) / a0;
    a2 = (1.0 - alpha) / a0;
}

void DeEsserNode::processNode(juce::AudioBuffer<float>& b)
{
    juce::ScopedNoDenormals noDenormals;
    auto* x = b.getWritePointer(0);
    const int n = b.getNumSamples();
    sanitise(x, n); // one NaN in would stay in the filter and envelope for good

    frequency.setTargetValue(frequencyParam->load());
    const double threshold = thresholdParam->load(), range = rangeParam->load();
    const double attack = std::exp(-1.0 / (0.001 * sampleRate));
    const double release = std::exp(-1.0 / (0.050 * sampleRate));
    const double decay = std::exp(-1.0 / (0.005 * sampleRate));

    for (int i = 0; i < n; ++i)
    {
        if (frequency.isSmoothing()) setFrequency(frequency.getNextValue());
        const double in = x[i], band = b0 * in + s1; // transposed direct form II
        s1 = s2 - a1 * band;
        s2 = -b0 * in - a2 * band;

        envelope = std::max(std::abs(band), envelope * decay); // holds between sine peaks
        if (envelope < 1e-12) envelope = 0.0;
        const double target = juce::jlimit(0.0, range, (juce::Decibels::gainToDecibels(envelope, -120.0) - threshold) * 0.75); // 4:1
        const double c = target > grDb ? attack : release;
        grDb = c * grDb + (1.0 - c) * target;
        if (grDb < 1e-6) grDb = 0.0;

        if (grDb > 0.0) x[i] = (float) (in + (juce::Decibels::decibelsToGain(-grDb) - 1.0) * band);
    }
    gainReductionMeter.gainReduction.store((float) grDb);
}
}
