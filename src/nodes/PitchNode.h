#pragma once
#include <cstdint>
#include <vector>
#include "engine/NodeBase.h"

namespace micchain
{
// typeId "pitch", display "Pitch Shift". Mono. Params (apvts id / unit / range / default):
//   "pitch"    st  -3..0  -1   lowers the voice
//   "formant"  st  -3..0   0   moves the vocal-tract resonances separately; 0 keeps them where they are (most natural)
// Pitch-synchronous overlap-add for one voice, 70..400 Hz: two read heads crossfade once per output period. A head reads
// at the formant ratio; the distance between heads sets the pitch. Unvoiced sound (s, f, breath) is not repitched.
// LATENCY: always 10 ms (round(0.010 * sr)); a voiced sound moves by at most half a pitch period around that.
// 10 ms is the least that works at 70 Hz and -3 st: P/2 + (P / pitchRatio) * (1 - formantRatio) = 9.8 ms, P = 1/70 s.
class PitchNode : public NodeBase
{
public:
    PitchNode();
    juce::String getTypeId() const override { return "pitch"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void reset() override;

protected:
    void processNode(juce::AudioBuffer<float>&) override;

private:
    // Reads the input at t + offset + (t - centre) * slope; all in samples, t = output time.
    struct Grain { double centre = 0, offset = 0, slope = 0; bool aligned = false; }; // aligned = placed on a voiced cycle

    void push(float x) noexcept;
    void detectPeriod() noexcept;
    double refine(double coarse) const noexcept;
    void nextGrain(double pitchRatio, double formantRatio) noexcept;
    float read(const Grain&, double t) const noexcept;
    double likeness() noexcept;

    double sampleRate = 48000.0;
    std::atomic<float>* pitchParam;
    std::atomic<float>* formantParam;
    std::vector<float> ring;                 // input history, power-of-two size
    std::int64_t mask = 0, now = 0;          // now = index of the newest input sample
    int latency = 0;

    std::vector<float> low, window;          // input averaged down to ~12 kHz (ring), and the same in time order
    std::vector<double> score;               // normalised autocorrelation per lag
    int decimation = 1, minLag = 1, maxLag = 1, lowPos = 0, sumCount = 0, hop = 1, hopCount = 0;
    float sum = 0.f;
    double period = 0;                       // samples; 0 = unvoiced

    Grain from, to;                          // crossfading from -> to over [fadeStart, fadeStart + fadeLen]
    double fadeStart = 0, fadeLen = 1;
    float similarity = 1.f;                  // of from and to over the fade; below 1 the crossfade is made up to equal power
    float fromMean = 0.f, toMean = 0.f;      // their means over the fade, set with similarity
};
}
