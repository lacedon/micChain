#pragma once
#include <juce_dsp/juce_dsp.h>
#include "engine/NodeBase.h"

namespace micchain
{
// typeId "deesser", display "De-esser". Zero latency, mono. One RBJ band-pass (0 dB peak, Q 2) is both the detector
// and the cut: out = x + (gain - 1) * band, a bell cut of exactly `gain` at the centre and exactly x when gain is 1.
// Params (apvts ids / units / range / default):
//   "frequency" Hz 4000..10000 6300  band centre; changes glide over 20 ms (no clicks)
//   "threshold" dB   -60..0     -35  peak level of the band above which it is turned down (4:1)
//   "range"     dB     0..24      6  most the band is turned down; 0 = off
// Fixed: attack 1 ms, release 50 ms (GR smoothing in dB), detector peak decay 5 ms.
// gainReductionMeter.gainReduction follows Meter.h: dB, >= 0 means reduction, 0 when idle.
class DeEsserNode : public NodeBase
{
public:
    DeEsserNode();
    juce::String getTypeId() const override { return "deesser"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void reset() override;

protected:
    void processNode(juce::AudioBuffer<float>&) override;

private:
    void setFrequency(double hz) noexcept;

    double sampleRate = 48000.0;
    std::atomic<float>* frequencyParam;
    std::atomic<float>* thresholdParam;
    std::atomic<float>* rangeParam;
    juce::SmoothedValue<double, juce::ValueSmoothingTypes::Multiplicative> frequency;
    double b0 = 0.0, a1 = 0.0, a2 = 0.0; // normalised; b1 == 0, b2 == -b0
    double s1 = 0.0, s2 = 0.0, envelope = 0.0, grDb = 0.0;
};
}
