#include "EqNode.h"
#include <complex>
#include "ParamUnits.h"
namespace micchain
{
static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    using P = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    const auto defs = EqNode::defaultSpecs();
    for (int i = 0; i < EqNode::kNumBands; ++i)
    {
        const auto n = juce::String(i + 1);
        const auto& d = defs[(size_t) i];
        l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { "b" + n + "_on", 1 }, "Band " + n + " On", d.on));
        l.add(std::make_unique<P>(juce::ParameterID { "b" + n + "_freq", 1 }, "Band " + n + " Freq",
                                  R(20.f, i == 0 ? 500.f : 20000.f, 0.f, 0.3f), (float) d.freq, units("Hz")));
        if (i != 0)
            l.add(std::make_unique<P>(juce::ParameterID { "b" + n + "_gain", 1 }, "Band " + n + " Gain", R(-18.f, 18.f), 0.f, units("dB")));
        l.add(std::make_unique<P>(juce::ParameterID { "b" + n + "_q", 1 }, "Band " + n + " Q", R(0.1f, 10.f, 0.f, 0.4f), (float) d.q, units("")));
    }
    return l;
}
EqNode::EqNode() : NodeBase(layout())
{
    for (int i = 0; i < kNumBands; ++i)
        for (int k = 0; k < 4; ++k)
        {
            static const char* const suffix[] = { "_on", "_freq", "_gain", "_q" };
            auto* p = apvts.getRawParameterValue("b" + juce::String(i + 1) + suffix[k]);
            params[(size_t) i][(size_t) k] = p; // null for band1 gain
        }
    prepareToPlay(sampleRate, 0);
}
void EqNode::prepareToPlay(double sr, int)
{
    sampleRate = sr;
    fadeLength = juce::roundToInt(0.02 * sr);
    reset();
}
void EqNode::reset() { bands = {}; }
std::array<EqNode::BandSpec, EqNode::kNumBands> EqNode::defaultSpecs()
{
    return { { { BandType::LowCut, 80, 0, 0.707, false }, { BandType::LowShelf, 120, 0, 0.707, true },
               { BandType::Bell, 400, 0, 1, true },       { BandType::Bell, 1000, 0, 1, true },
               { BandType::Bell, 3500, 0, 1, true },      { BandType::HighShelf, 8000, 0, 0.707, true } } };
}
EqNode::Coeffs EqNode::makeCoeffs(const BandSpec& s, double sr)
{
    if (!s.on) return {};
    const double w0 = juce::MathConstants<double>::twoPi * std::min(s.freq, 0.49 * sr) / sr;
    const double cs = std::cos(w0), alpha = std::sin(w0) / (2.0 * s.q);
    const double A = std::pow(10.0, s.gainDb / 40.0), sA2 = 2.0 * std::sqrt(A) * alpha;
    double b0, b1, b2, a0, a1, a2;
    switch (s.type)
    {
        case BandType::LowCut:
            b0 = b2 = (1 + cs) / 2; b1 = -(1 + cs);
            a0 = 1 + alpha; a1 = -2 * cs; a2 = 1 - alpha;
            break;
        case BandType::LowShelf:
            b0 = A * ((A + 1) - (A - 1) * cs + sA2); b1 = 2 * A * ((A - 1) - (A + 1) * cs); b2 = A * ((A + 1) - (A - 1) * cs - sA2);
            a0 = (A + 1) + (A - 1) * cs + sA2; a1 = -2 * ((A - 1) + (A + 1) * cs); a2 = (A + 1) + (A - 1) * cs - sA2;
            break;
        case BandType::HighShelf:
            b0 = A * ((A + 1) + (A - 1) * cs + sA2); b1 = -2 * A * ((A - 1) + (A + 1) * cs); b2 = A * ((A + 1) + (A - 1) * cs - sA2);
            a0 = (A + 1) - (A - 1) * cs + sA2; a1 = 2 * ((A - 1) - (A + 1) * cs); a2 = (A + 1) - (A - 1) * cs - sA2;
            break;
        default: // Bell
            b0 = 1 + alpha * A; b1 = -2 * cs; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * cs; a2 = 1 - alpha / A;
    }
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

double EqNode::magnitudeDb(const std::array<BandSpec, kNumBands>& specs, double f, double sr)
{
    const auto z1 = std::polar(1.0, -juce::MathConstants<double>::twoPi * f / sr), z2 = z1 * z1;
    double db = 0;
    for (const auto& s : specs)
    {
        if (!s.on) continue;
        const auto c = makeCoeffs(s, sr);
        db += 20.0 * std::log10(std::abs((c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2)));
    }
    return db;
}

double EqNode::Filter::process(double in) noexcept
{
    const double out = c.b0 * in + s1;
    s1 = c.b1 * in - c.a1 * out + s2;
    s2 = c.b2 * in - c.a2 * out;
    return out;
}

// Small changes, and with them a drag, go on with the old filter's memory: a narrow, low filter needs longer than a crossfade
// to build up, so an empty one would lose its effect each time. After a bigger change that memory would ring: start empty.
static bool isSmallChange(const EqNode::BandSpec& a, const EqNode::BandSpec& b)
{
    auto within = [](double x, double y, double factor) { return x <= y * factor && y <= x * factor; };
    return a.on && b.on && within(a.freq, b.freq, 1.25) && within(a.q, b.q, 2.0) && std::abs(a.gainDb - b.gainDb) <= 12.0;
}

void EqNode::processNode(juce::AudioBuffer<float>& b)
{
    juce::ScopedNoDenormals noDenormals;
    auto* x = b.getWritePointer(0);
    const int n = b.getNumSamples();
    const auto defs = defaultSpecs();
    for (int i = 0; i < kNumBands; ++i)
    {
        const auto& p = params[(size_t) i];
        auto spec = defs[(size_t) i];
        spec.on = p[0]->load() > 0.5f;
        spec.freq = p[1]->load();
        spec.gainDb = p[2] != nullptr ? p[2]->load() : 0.0;
        spec.q = p[3]->load();
        auto& band = bands[(size_t) i];
        const auto& a = band.applied;
        if (band.fadeLeft == 0 && (spec.on != a.on || spec.freq != a.freq || spec.gainDb != a.gainDb || spec.q != a.q))
        {
            if (a.freq > 0) { band.old = band.now; band.fadeLeft = fadeLength; }
            if (!isSmallChange(a, spec)) band.now = {};
            band.now.c = makeCoeffs(spec, sampleRate);
            band.applied = spec;
        }
        if (!a.on && band.fadeLeft == 0) continue;

        auto filter = band.now;
        int k = 0;
        for (; k < n && band.fadeLeft > 0; ++k, --band.fadeLeft)
        {
            const double in = x[k], out = filter.process(in);
            x[k] = (float) (out + (band.old.process(in) - out) * band.fadeLeft / fadeLength);
        }
        for (; k < n; ++k) x[k] = (float) filter.process(x[k]);
        band.now = filter;
    }
}
}
