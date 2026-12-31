#include "LimiterNode.h"
#include "ParamUnits.h"
namespace micchain
{
static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    using P = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<P>(juce::ParameterID { "ceiling", 1 }, "Ceiling", R(-24.f, 0.f), -1.f, units("dB")));
    l.add(std::make_unique<P>(juce::ParameterID { "release", 1 }, "Release", R(1.f, 1000.f), 50.f, units("ms")));
    l.add(std::make_unique<P>(juce::ParameterID { "lookahead", 1 }, "Lookahead", R(0.f, 3.f), 0.f, units("ms")));
    return l;
}
static float ceilingGain(juce::AudioProcessorValueTreeState& a) { return juce::Decibels::decibelsToGain(a.getRawParameterValue("ceiling")->load()); }
LimiterNode::LimiterNode() : NodeBase(layout()) {}
void LimiterNode::prepareToPlay(double sr, int)
{
    sampleRate = sr;
    delay.resize((size_t) std::ceil(0.003 * sr) + 1); // allocated here, never in processNode
    const int latency = juce::roundToInt(apvts.getRawParameterValue("lookahead")->load() * sr / 1000.0);
    window = std::min(latency, (int) delay.size() - 1) + 1;
    ceiling.reset(sr, 0.02);
    reset();
    setLatencySamples(window - 1);
}

void LimiterNode::reset()
{
    std::fill(delay.begin(), delay.end(), 0.f);
    pos = 0;
    gain = 1.f;
    ceiling.setCurrentAndTargetValue(ceilingGain(apvts));
}

void LimiterNode::processNode(juce::AudioBuffer<float>& b)
{
    juce::ScopedNoDenormals noDenormals;
    ceiling.setTargetValue(ceilingGain(apvts));
    const float rel = std::exp(-1.f / (0.001f * apvts.getRawParameterValue("release")->load() * (float) sampleRate));

    auto* x = b.getWritePointer(0);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const float top = ceiling.getNextValue();
        const float knee = top * 0.99f, room = top - knee; // ~-0.09 dB; gain stage targets the knee, so the clip is only a safety net
        delay[(size_t) pos] = x[i];
        pos = (pos + 1) % window;
        const float out = delay[(size_t) pos]; // oldest sample = input delayed by window-1 = latency

        // shortcut: O(window) max per sample (<=145 ops), use a monotonic deque if the window grows
        float peak = 0.f; // newest input is in the window, so gain drops `latency` samples before it is output
        for (int k = 0; k < window; ++k) peak = std::max(peak, std::abs(delay[(size_t) k]));
        const float target = peak > knee ? knee / peak : 1.f;
        gain = std::min(1.f - rel * (1.f - gain), target); // instant attack, smoothed release
        if (1.f - gain < 1e-6f) gain = 1.f;

        // safety net: gain already holds peaks at the knee, so this never engages in normal operation
        const float y = out * gain, a = std::abs(y);
        const float clipped = a <= knee ? a : std::min(top, knee + room * std::tanh((a - knee) / room));
        x[i] = std::copysign(clipped, y);
    }
    gainReductionMeter.gainReduction.store(-juce::Decibels::gainToDecibels(gain, -120.f));
}
}
