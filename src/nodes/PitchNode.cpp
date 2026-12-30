#include "PitchNode.h"
#include "ParamUnits.h"
#include "engine/Sanitise.h"
#include <numeric>
namespace micchain
{
static constexpr double kMinHz = 70.0, kMaxHz = 400.0, kUnvoicedGrain = 0.005;

static juce::AudioProcessorValueTreeState::ParameterLayout layout()
{
    using P = juce::AudioParameterFloat;
    using R = juce::NormalisableRange<float>;
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<P>(juce::ParameterID { "pitch", 1 }, "Pitch", R(-3.f, 0.f, 0.1f), -1.f, units("st")));
    l.add(std::make_unique<P>(juce::ParameterID { "formant", 1 }, "Formant", R(-3.f, 0.f, 0.1f), 0.f, units("st")));
    return l;
}

// Sum of a[i] * b[i] in sixteen partial sums, so that the compiler may use SIMD (it must not reorder a single float sum).
static float dot(const float* a, const float* b, int n) noexcept
{
    float lanes[16] = {}, sum = 0.f;
    int i = 0;
    for (; i + 16 <= n; i += 16)
        for (int k = 0; k < 16; ++k) lanes[k] += a[i + k] * b[i + k];
    for (; i < n; ++i) sum += a[i] * b[i];
    for (float v : lanes) sum += v;
    return sum;
}

PitchNode::PitchNode()
    : NodeBase(layout()),
      pitchParam(apvts.getRawParameterValue("pitch")),
      formantParam(apvts.getRawParameterValue("formant"))
{
    prepareToPlay(sampleRate, 0);
}

void PitchNode::prepareToPlay(double sr, int)
{
    sampleRate = sr;
    latency = juce::roundToInt(0.007 * sr);
    ring.assign((size_t) juce::nextPowerOfTwo((int) (0.064 * sr)), 0.f); // all buffers are allocated here only
    mask = (std::int64_t) ring.size() - 1;

    decimation = std::max(1, juce::roundToInt(sr / 12000.0));
    minLag = (int) std::floor(sr / decimation / kMaxHz);
    maxLag = (int) std::ceil(sr / decimation / kMinHz);
    low.assign((size_t) (2 * maxLag + 2), 0.f);
    window.assign(low.size(), 0.f);
    score.assign((size_t) maxLag + 2, 0.0);
    hop = std::max(1, (int) (0.00135 * sr));
    // refine() compares (window - maxLag - 1) decimated samples at lags of up to (maxLag + 3) decimated samples.
    stride = std::max(1, decimation / 4);
    phaseSize = ((int) low.size() + 2) * decimation / stride + 1;
    phases.assign((size_t) (stride * phaseSize), 0.f);
    reset();
    setLatencySamples(latency);
}

void PitchNode::reset()
{
    std::fill(ring.begin(), ring.end(), 0.f);
    std::fill(low.begin(), low.end(), 0.f);
    now = -1;
    lowPos = sumCount = hopCount = 0;
    sum = 0.f;
    period = 0;
    fadeStart = 0;
    fadeLen = kUnvoicedGrain * sampleRate;
    from = {};
    to = { fadeLen, 0, 0 };
    similarity = 1.f;
}

void PitchNode::push(float x) noexcept
{
    ring[(size_t) (++now & mask)] = x;
    sum += x;
    if (++sumCount == decimation)
    {
        low[(size_t) lowPos] = sum / (float) decimation;
        lowPos = (lowPos + 1) % (int) low.size();
        sum = 0.f;
        sumCount = 0;
    }
    if (++hopCount >= hop) { hopCount = 0; detectPeriod(); }
}

// McLeod's normalised autocorrelation: the first lag scoring close to the best one is the period (avoids octave errors).
void PitchNode::detectPeriod() noexcept
{
    const int size = (int) low.size(), n = size - maxLag - 1;
    for (int i = 0; i < size; ++i) window[(size_t) i] = low[(size_t) ((lowPos + i) % size)];
    const float* x = window.data() + size - n;
    // A constant offset repeats at every lag, so it would pass for a voice. Take off the mean of the newest stretch only:
    // with the whole window's mean, older sound would leave a quiet newest stretch sitting on a constant.
    const float mean = std::accumulate(x, x + n, 0.f) / (float) n;
    for (auto& v : window) v -= mean;
    double energy = 0;
    for (int i = 0; i < n; ++i) energy += x[i] * x[i];
    period = 0;
    if (energy < 1e-7 * n) return; // below -70 dBFS

    double best = 0;
    for (int lag = minLag - 1; lag <= maxLag + 1; ++lag)
    {
        const float* y = x - lag;
        score[(size_t) lag] = 2.0 * dot(x, y, n) / (energy + dot(y, y, n));
        if (lag >= minLag && lag <= maxLag) best = std::max(best, score[(size_t) lag]);
    }
    if (best < 0.7) return;
    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        const double a = score[(size_t) lag - 1], b = score[(size_t) lag], c = score[(size_t) lag + 1];
        if (b <= 0.9 * best || b < a || b < c) continue;
        const double curve = a - 2.0 * b + c;
        period = refine((lag + (curve < 0 ? 0.5 * (a - c) / curve : 0.0)) * decimation);
        return;
    }
}

// The ~12 kHz estimate is too coarse to overlap high harmonics: search again next to it in the full-rate history.
double PitchNode::refine(double coarse) noexcept
{
    const int length = ((int) low.size() - maxLag - 1) * decimation, count = (length + stride - 1) / stride;
    const int first = juce::roundToInt(coarse) - decimation, last = first + 2 * decimation + 1;
    // Only every stride-th sample is compared. Sorted into stride rows, newest first, each sum runs over adjacent floats.
    const int ages = (count - 1) * stride + last + 1;
    for (int age = 0; age < ages; ++age)
        phases[(size_t) (age % stride * phaseSize + age / stride)] = ring[(size_t) ((now - age) & mask)];
    const float* a = phases.data();
    const double newest = dot(a, a, count);
    double previous = 0, best = 0, before = 0, after = 0;
    int bestLag = 0;
    for (int lag = first - 1; lag <= last; ++lag)
    {
        const float* b = a + lag % stride * phaseSize + lag / stride;
        const double energy = newest + dot(b, b, count), s = energy > 0 ? 2.0 * dot(a, b, count) / energy : 0.0;
        if (lag == bestLag + 1) after = s;
        if (lag >= first && lag <= first + 2 * decimation && s > best) { best = s; bestLag = lag; before = previous; after = s; }
        previous = s;
    }
    const double curve = before - 2.0 * best + after;
    return curve < 0 && before <= best && after <= best ? bestLag + 0.5 * (before - after) / curve : coarse;
}

void PitchNode::nextGrain(double pitchRatio, double formantRatio) noexcept
{
    constexpr double twoPi = juce::MathConstants<double>::twoPi;
    fadeStart += fadeLen;
    from = to;
    const bool voiced = period > 0;
    fadeLen = voiced ? period / pitchRatio : kUnvoicedGrain * sampleRate;
    to = { fadeStart + fadeLen, 0, formantRatio - 1.0 };
    similarity = 1.f;
    if (! voiced && formantRatio != 1.0) similarity = (float) likeness();
    if (! voiced || (pitchRatio == 1.0 && formantRatio == 1.0)) return; // offset 0: plain delay

    // Same point of the cycle as the previous grain, nearest to the output time.
    double offset = std::remainder(from.offset - fadeLen, period);
    // Keep the point where the cycle's energy is centred (circular mean, so no jumps between equal peaks) at the grain
    // centre; without this a glottal pulse can fall between two grains and be heard twice. The first grain of a voiced
    // sound goes there at once. Later ones only creep: every correction also bends the output pitch.
    const double stepRe = std::cos(twoPi / period), stepIm = std::sin(twoPi / period);
    double re = 0, im = 0, c = 1, s = 0; // (c, s) turns once per period
    for (int k = 0, n = juce::roundToInt(period); k < n; ++k)
    {
        const double v = ring[(size_t) ((now - k) & mask)];
        re += v * v * c;
        im += v * v * s;
        const double next = c * stepRe - s * stepIm;
        s = c * stepIm + s * stepRe;
        c = next;
    }
    const double centre = (double) now - std::atan2(im, re) * period / twoPi;
    offset += (from.aligned ? 0.02 : 1.0) * std::remainder(centre - (to.centre + offset), period);
    to.aligned = true;
    to.offset = std::remainder(offset, period);
    // A head may not pass the newest input (read() looks two samples ahead): take the same point one cycle earlier.
    if (to.offset > latency - 2 - fadeLen * (1.0 - formantRatio)) to.offset -= period;
}

// Correlation of the two heads over the coming fade, each around its own mean: a DC offset is alike in both whatever the
// rest does. The fade out of a voiced grain can reach about 4 ms past the newest sample here; read() clamps that.
double PitchNode::likeness() noexcept
{
    double p1 = 0, q1 = 0, pq = 0, pp = 0, qq = 0;
    int n = 0;
    for (double t = std::ceil(fadeStart); t < fadeStart + fadeLen; ++t, ++n)
    {
        const double p = read(from, t), q = read(to, t);
        p1 += p; q1 += q; pq += p * q; pp += p * p; qq += q * q;
    }
    fromMean = (float) (p1 / n);
    toMean = (float) (q1 / n);
    pq -= p1 * q1 / n; pp -= p1 * p1 / n; qq -= q1 * q1 / n;
    return pp > 0 && qq > 0 ? juce::jlimit(0.0, 1.0, pq / std::sqrt(pp * qq)) : 1.0;
}

float PitchNode::read(const Grain& g, double t) const noexcept
{
    // Never past the newest input (the interpolator looks two samples ahead); likeness(), looking ahead, gets that far.
    const double pos = std::min(t + g.offset + (t - g.centre) * g.slope, (double) (now - 2)), whole = std::floor(pos);
    const float f = (float) (pos - whole);
    auto at = [&](int k) { return ring[(size_t) (((std::int64_t) whole + k) & mask)]; };
    if (f == 0.f) return at(0);
    const float a = at(-1), b = at(0), c = at(1), d = at(2); // Catmull-Rom
    return b + 0.5f * f * (c - a + f * (2.f * a - 5.f * b + 4.f * c - d + f * (3.f * (b - c) + d - a)));
}

void PitchNode::processNode(juce::AudioBuffer<float>& b)
{
    juce::ScopedNoDenormals noDenormals;
    auto* x = b.getWritePointer(0);
    const int n = b.getNumSamples();
    sanitise(x, n); // one NaN would stay in the history until it is overwritten, and break the pitch detector

    const double pitchRatio = std::exp2(pitchParam->load() / 12.0);
    const double formantRatio = std::exp2(formantParam->load() / 12.0);
    for (int i = 0; i < n; ++i)
    {
        push(x[i]);
        const double t = (double) (now - latency);
        if (t >= fadeStart + fadeLen) nextGrain(pitchRatio, formantRatio); // settings change only here, so they never click
        const float w = t < 0 ? 0.f : 0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * (float) ((t - fadeStart) / fadeLen));
        const float p = read(from, t), q = read(to, t);
        float y = p + w * (q - p);
        // Unrelated heads (a formant shift on hiss) lose power in the middle of the fade, once per grain: audible as a buzz.
        // Only what moves is made up: the mean (DC) crossfades without loss.
        if (similarity < 1.f)
        {
            const float mean = fromMean + w * (toMean - fromMean);
            y = mean + (y - mean) / std::sqrt(1.f - 2.f * w * (1.f - w) * (1.f - similarity));
        }
        x[i] = y;
    }
}
}
