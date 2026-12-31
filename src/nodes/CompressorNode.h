#pragma once
#include <juce_dsp/juce_dsp.h>
#include "engine/NodeBase.h"

namespace micchain
{
// typeId "compressor", display "Compressor". Zero latency, mono, feed-forward, log-domain, soft knee.
// Params (apvts ids / units / range / default):
//   "threshold" dB   -60..0   -20
//   "ratio"     :1     1..20    4
//   "knee"      dB     0..24    6   (0 = hard knee)
//   "attack"    ms   0.1..200  10   GR smoothing time constant when GR increases (dB domain)
//   "release"   ms     5..2000 100  GR smoothing time constant when GR decreases (dB domain)
//   "makeup"    dB     0..24    0   smoothed (20 ms)
//   "detector"  choice {Peak, RMS} (index 0/1) default Peak; RMS window ~10 ms.
// Detector level convention: Peak = |x| in dBFS (sine of peak amplitude A -> dB(A));
//   RMS = 20log10(sqrt(mean(x^2))) (sine of peak amplitude A -> dB(A) - 3.01).
// gainReductionMeter.gainReduction follows Meter.h: dB, >= 0 means reduction (excludes makeup), ~0 when idle.
class CompressorNode : public NodeBase
{
public:
    CompressorNode();
    juce::String getTypeId() const override { return "compressor"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void reset() override; // only makeup: one that changed during a bypass applies at once

    // Static curve (Giannoulis/Reiss): returns OUTPUT level in dB for input level inDb. With W = kneeDb, T = thresholdDb:
    //   2(x-T) < -W        : y = x
    //   2|x-T| <= W        : y = x + (1/R - 1) (x - T + W/2)^2 / (2W)
    //   2(x-T) >  W        : y = T + (x-T)/R         (W == 0 -> hard knee)
    // Gain reduction in dB is inDb - staticCurveDb(...) (>= 0).
    static float staticCurveDb(float inDb, float thresholdDb, float ratio, float kneeDb);

protected:
    void processNode(juce::AudioBuffer<float>&) override;

private:
    double sampleRate = 48000.0;
    float grDb = 0.f, rmsMeanSq = 0.f, peakEnv = 0.f;
    juce::SmoothedValue<float> makeup; // linear gain
};
}
