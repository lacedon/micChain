#pragma once
#include <juce_dsp/juce_dsp.h>
#include "engine/NodeBase.h"

namespace micchain
{
// typeId "gate", display "Noise Gate". Zero latency, mono.
// Params (apvts ids / units / range / default):
//   "threshold"  dB  -80..0   -50   gate opens when detector level >= threshold
//   "range"      dB   0..80    40   attenuation when closed (closed gain = -range dB)
//   "attack"     ms 0.1..50     1   closed -> open gain ramp time
//   "hold"       ms    0..500  50   gate stays open this long after level drops below the close level
//   "release"    ms    5..1000 100  open -> closed gain ramp time
//   "hysteresis" dB    0..12    4   closes at (threshold - hysteresis)
// Detector: peak/envelope of the input through a 2nd-order ~80 Hz sidechain HPF (audio path is unfiltered).
// gainReductionMeter.gainReduction follows Meter.h: dB, >= 0 means reduction (== range when closed, ~0 when open).
class GateNode : public NodeBase
{
public:
    GateNode();
    juce::String getTypeId() const override { return "gate"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;

protected:
    void processNode(juce::AudioBuffer<float>&) override;

private:
    double sampleRate = 48000.0;
    juce::dsp::IIR::Filter<float> sidechainHpf;
    float envelope = 0.f, envDecay = 0.f;
    float gainDb = 0.f;     // current gate gain in dB (0 .. -range)
    int holdLeft = 0;       // samples of hold remaining
    bool open = false;
};
}
