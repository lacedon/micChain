#include "CompressorNode.h"
#include "ParamUnits.h"
namespace micchain
{
static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    using P = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<P>(juce::ParameterID { "threshold", 1 }, "Threshold", R(-60.f, 0.f), -20.f, units("dB")));
    l.add(std::make_unique<P>(juce::ParameterID { "ratio", 1 }, "Ratio", R(1.f, 20.f), 4.f, units("")));
    l.add(std::make_unique<P>(juce::ParameterID { "knee", 1 }, "Knee", R(0.f, 24.f), 6.f, units("dB")));
    l.add(std::make_unique<P>(juce::ParameterID { "attack", 1 }, "Attack", R(0.1f, 200.f), 10.f, units("ms")));
    l.add(std::make_unique<P>(juce::ParameterID { "release", 1 }, "Release", R(5.f, 2000.f), 100.f, units("ms")));
    l.add(std::make_unique<P>(juce::ParameterID { "makeup", 1 }, "Makeup", R(0.f, 24.f), 0.f, units("dB")));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID { "detector", 1 }, "Detector",
                                                       juce::StringArray { "Peak", "RMS" }, 0));
    return l;
}

CompressorNode::CompressorNode() : NodeBase(layout()) {}
static float makeupGain(juce::AudioProcessorValueTreeState& a) { return juce::Decibels::decibelsToGain(a.getRawParameterValue("makeup")->load()); }
void CompressorNode::prepareToPlay(double sr, int)
{
    sampleRate = sr;
    grDb = rmsMeanSq = peakEnv = 0.f;
    makeup.reset(sr, 0.02);
    reset();
}
void CompressorNode::reset() { makeup.setCurrentAndTargetValue(makeupGain(apvts)); }
float CompressorNode::staticCurveDb(float x, float t, float r, float w)
{
    const float d = x - t, slope = 1.f / r - 1.f;
    if (2.f * d < -w) return x;
    if (w > 0.f && 2.f * std::abs(d) <= w) return x + slope * (d + w / 2.f) * (d + w / 2.f) / (2.f * w);
    return t + d / r;
}

void CompressorNode::processNode(juce::AudioBuffer<float>& b)
{
    auto p = [this](const char* id) { return apvts.getRawParameterValue(id)->load(); };
    const float thr = p("threshold"), ratio = p("ratio"), knee = p("knee");
    const bool rms = p("detector") > 0.5f;
    const float aCoef = std::exp(-1.f / (0.001f * p("attack") * (float) sampleRate));
    const float rCoef = std::exp(-1.f / (0.001f * p("release") * (float) sampleRate));
    const float peakDecay = std::exp(-1.f / (0.005f * (float) sampleRate));
    const float rmsCoef = std::exp(-1.f / (0.010f * (float) sampleRate));
    makeup.setTargetValue(makeupGain(apvts));

    auto* x = b.getWritePointer(0);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        float levelDb;
        if (rms)
        {
            rmsMeanSq = rmsCoef * rmsMeanSq + (1.f - rmsCoef) * x[i] * x[i];
            if (rmsMeanSq < 1e-24f) rmsMeanSq = 0.f; // avoid denormals on silence
            levelDb = 10.f * std::log10(std::max(rmsMeanSq, 1e-24f));
        }
        else
            {
            peakEnv = std::max(std::abs(x[i]), peakEnv * peakDecay); // holds between sine peaks
            if (peakEnv < 1e-12f) peakEnv = 0.f;
            levelDb = juce::Decibels::gainToDecibels(peakEnv, -120.f);
        }

        const float target = std::max(0.f, levelDb - staticCurveDb(levelDb, thr, ratio, knee));
        const float c = target > grDb ? aCoef : rCoef;
        grDb = c * grDb + (1.f - c) * target;
        if (grDb < 1e-6f) grDb = 0.f;

        x[i] *= juce::Decibels::decibelsToGain(-grDb) * makeup.getNextValue();
    }
    gainReductionMeter.gainReduction.store(grDb);
}
}
