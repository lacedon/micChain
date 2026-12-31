#pragma once
#include <array>
#include <juce_dsp/juce_dsp.h>
#include "engine/NodeBase.h"

namespace micchain
{
// typeId "eq", display "EQ". Zero latency, mono, 6 bands of RBJ-cookbook biquads in series.
// v1 simplification: band TYPES ARE FIXED per band (no per-band "type" param):
//   band1 LowCut (HPF 12 dB/oct), band2 LowShelf, band3/4/5 Bell, band6 HighShelf.
// Params per band n = 1..6 (apvts ids / range / default):
//   "bN_on"   bool          band1 false, bands 2..6 true (all flat, so the default node is a null)
//   "bN_freq" Hz  band1 20..500 (def 80); bands 2..6 20..20000 (def 120 / 400 / 1000 / 3500 / 8000)
//   "bN_gain" dB  -18..+18  default 0   (NOT present for band1: low cut has no gain)
//   "bN_q"        0.1..10   default 0.707 for bands 1,2,6; 1.0 for bells
// Shelves use RBJ alpha = sin(w0)/(2Q) (Q 0.707 = maximally flat shelf slope).
// Coefficients are recomputed only when a parameter changed since the last block (audio thread, no allocation).
// A changed band crossfades from its old filter to a new one over 20 ms; a change during that waits for its end.
// The new filter goes on with the old one's memory if the change is small (up to a quarter in frequency, 2x in Q, 12 dB).
// Latency 0.
class EqNode : public NodeBase
{
public:
    enum class BandType { LowCut, LowShelf, Bell, HighShelf };
    static constexpr int kNumBands = 6;

    struct BandSpec
    {
        BandType type = BandType::Bell;
        double freq = 1000.0, gainDb = 0.0, q = 1.0;
        bool on = true;
    };
    // Normalised biquad (a0 == 1): y = b0 x + b1 x1 + b2 x2 - a1 y1 - a2 y2 (transfer fn (b0+b1 z^-1+b2 z^-2)/(1+a1 z^-1+a2 z^-2)).
    // An "off" band yields identity {1,0,0,0,0}. LowCut ignores gainDb.
    struct Coeffs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

    EqNode();
    juce::String getTypeId() const override { return "eq"; }
    void prepareToPlay(double sampleRate, int maxBlock) override;
    void reset() override;

    // Pure API shared with the UI curve. Fixed types per band as above; default-parameter specs (== apvts defaults).
    static std::array<BandSpec, kNumBands> defaultSpecs();
    static Coeffs makeCoeffs(const BandSpec&, double sampleRate);
    // Combined magnitude response (dB) of all ON bands at freqHz, evaluated from makeCoeffs().
    static double magnitudeDb(const std::array<BandSpec, kNumBands>&, double freqHz, double sampleRate);

protected:
    void processNode(juce::AudioBuffer<float>&) override;

private:
    double sampleRate = 48000.0;
    int fadeLength = 0; // samples
    // Transposed direct form II. By default it changes nothing, like a band that is off.
    struct Filter
    {
        Coeffs c;
        double s1 = 0, s2 = 0;
        double process(double in) noexcept;
    };
    struct Band
    {
        BandSpec applied { .freq = -1.0 }; // what `now` was made from (change detection); -1: nothing yet, so no crossfade
        Filter now, old;                   // old: heard for another fadeLeft samples
        int fadeLeft = 0;
    };
    std::array<Band, kNumBands> bands {};
    std::array<std::array<std::atomic<float>*, 4>, kNumBands> params {}; // on, freq, gain (null for band1), q
};
}
