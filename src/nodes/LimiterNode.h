#pragma once
#include <juce_dsp/juce_dsp.h>
#include "engine/NodeBase.h"

namespace micchain
{
// typeId "limiter", display "Limiter". Mono. Params (apvts id / unit / range / default):
//   "ceiling"   dB  -24..0    -1
//   "release"   ms    1..1000 50   gain recovery time constant (linear-gain domain)
//   "lookahead" ms    0..3     0
// Zero latency by default: instant-attack peak limiter whose gain holds peaks at the soft-clip knee (ceiling*0.99,
// ~-0.09 dB), plus a final tanh soft clip above the knee as a pure safety net (never engages normally;
// anything below the knee passes bit-transparently when the gain is 1). |out| <= 10^(ceiling/20) for every sample, always;
// a changed ceiling is reached in a straight line over 20 ms, and until then the bound is where it is at that sample.
// Not while it is switched on: NodeBase fades it in, so loud input is above the ceiling for up to 5 ms plus the lookahead.
// lookahead > 0: delay line preallocated for 3 ms at the prepared rate; gain derived from the lookahead window.
// LATENCY: read at prepareToPlay only: getLatencySamples() = round(lookahead ms * sr / 1000).
//   Changing "lookahead" later needs a re-prepare to take effect (documented limitation).
// gainReductionMeter.gainReduction: dB, >= 0 means reduction, ~0 when idle.
class LimiterNode : public NodeBase
{
public:
    LimiterNode();
    juce::String getTypeId() const override { return "limiter"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void reset() override;

protected:
    void processNode(juce::AudioBuffer<float>&) override;

private:
    double sampleRate = 48000.0;
    std::vector<float> delay; // lookahead window: last (latency+1) input samples
    int window = 1, pos = 0;
    float gain = 1.f; // smoothed linear gain, <= 1
    juce::SmoothedValue<float> ceiling; // linear
};
}
