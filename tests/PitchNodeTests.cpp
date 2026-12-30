#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <random>
#include <vector>
#include "AllocHook.h"
#include "engine/NodeRegistry.h"
#include "nodes/PitchNode.h"
using namespace micchain;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double kPi = 3.14159265358979323846;

struct Rig
{
    PitchNode n;
    double sr;
    int block;
    explicit Rig(double sampleRate = 48000.0, int blockSize = 64) : sr(sampleRate), block(blockSize) { prepare(); }
    void prepare() { n.setPlayConfigDetails(1, 1, sr, block); n.prepareToPlay(sr, block); }
    void set(const char* id, float plain)
    {
        auto* p = n.apvts.getParameter(id);
        REQUIRE(p != nullptr);
        p->setValueNotifyingHost(p->convertTo0to1(plain));
    }
    void both(float pitch, float formant) { set("pitch", pitch); set("formant", formant); }
    std::vector<float> run(std::vector<float> x)
    {
        juce::MidiBuffer m;
        for (size_t at = 0; at < x.size(); at += (size_t) block)
        {
            float* ch[] = { x.data() + at };
            juce::AudioBuffer<float> b(ch, 1, (int) std::min((size_t) block, x.size() - at));
            n.processBlock(b, m);
        }
        return x;
    }
};

// A synthetic vowel: harmonics of f0 under three formant resonances.
std::vector<float> voice(double f0, double seconds, double sr = 48000.0)
{
    std::vector<double> amp;
    for (int h = 1; h * f0 < 5000.0; ++h)
    {
        double g = 0;
        for (auto [f, b] : { std::pair { 700.0, 90.0 }, { 1200.0, 110.0 }, { 2600.0, 160.0 } })
            g += 1.0 / (1.0 + std::pow((h * f0 - f) / b, 2.0));
        amp.push_back(0.12 * g / std::sqrt((double) h));
    }
    std::vector<float> x((size_t) std::lround(seconds * sr));
    for (size_t i = 0; i < x.size(); ++i)
    {
        double v = 0;
        for (size_t h = 0; h < amp.size(); ++h) v += amp[h] * std::cos(2.0 * kPi * (double) (h + 1) * f0 * (double) i / sr);
        x[i] = (float) v;
    }
    return x;
}

std::vector<float> noise(float amp, int n)
{
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> d(-amp, amp);
    std::vector<float> x((size_t) n);
    for (auto& v : x) v = d(rng);
    return x;
}

// Fundamental in [lo, hi] Hz: the best normalised autocorrelation lag over 100 ms from the middle.
double f0Of(const std::vector<float>& x, double lo, double hi, double sr)
{
    const int n = (int) (0.1 * sr), from = (int) x.size() / 2;
    const int minLag = (int) (sr / hi), maxLag = (int) std::ceil(sr / lo);
    std::vector<double> s((size_t) (maxLag + 2), 0.0);
    for (int lag = minLag - 1; lag <= maxLag + 1; ++lag)
    {
        double cross = 0, a = 0, b = 0;
        for (int i = 0; i < n; ++i)
        {
            const double p = x[(size_t) (from + i)], q = x[(size_t) (from + i + lag)];
            cross += p * q; a += p * p; b += q * q;
        }
        s[(size_t) lag] = cross / std::sqrt(a * b + 1e-30);
    }
    int best = minLag;
    for (int lag = minLag; lag <= maxLag; ++lag) if (s[(size_t) lag] > s[(size_t) best]) best = lag;
    const double a = s[(size_t) best - 1], b = s[(size_t) best], c = s[(size_t) best + 1];
    return sr / (best + 0.5 * (a - c) / (a - 2.0 * b + c));
}

// Power-weighted mean frequency of the harmonics of f0 inside (lo, hi): where the formants sit.
double centroid(const std::vector<float>& x, double f0, double lo, double hi)
{
    double num = 0, den = 0;
    for (int h = 1; h * f0 < hi; ++h)
    {
        if (h * f0 <= lo) continue;
        double s = 0, c = 0;
        for (int i = 0; i < 24000; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos(2.0 * kPi * i / 24000.0), p = 2.0 * kPi * h * f0 * i / 48000.0;
            s += w * x[(size_t) (48000 + i)] * std::sin(p);
            c += w * x[(size_t) (48000 + i)] * std::cos(p);
        }
        num += h * f0 * (s * s + c * c);
        den += s * s + c * c;
    }
    return num / den;
}

// Power in the harmonics of f0 against everything else (dB), over 32768 samples from 48000: what is left is artefact.
double harmonicToRestDb(const std::vector<float>& x, double f0, double sr = 48000.0)
{
    constexpr int n = 32768;
    double total = 0, harmonic = 0, sum = 0, sum2 = 0;
    std::vector<double> w(n);
    for (int i = 0; i < n; ++i)
    {
        w[(size_t) i] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / n);
        sum += w[(size_t) i];
        sum2 += w[(size_t) i] * w[(size_t) i];
        total += std::pow(w[(size_t) i] * x[(size_t) (48000 + i)], 2);
    }
    for (int h = 1; h * f0 < 6000; ++h)
    {
        double s = 0, c = 0;
        for (int i = 0; i < n; ++i)
        {
            const double v = w[(size_t) i] * x[(size_t) (48000 + i)], p = 2.0 * kPi * h * f0 * i / sr;
            s += v * std::sin(p);
            c += v * std::cos(p);
        }
        harmonic += 2.0 * (s * s + c * c) / (sum * sum) * sum2;
    }
    return 10.0 * std::log10(harmonic / std::max(total - harmonic, total * 1e-9));
}
double rmsDb(const std::vector<float>& x, size_t from)
{
    double e = 0;
    for (size_t i = from; i < x.size(); ++i) e += (double) x[i] * x[i];
    return 10.0 * std::log10(e / (double) (x.size() - from));
}
float peakOf(const std::vector<float>& x) { float p = 0; for (float v : x) p = std::max(p, std::abs(v)); return p; }
float stepOf(const std::vector<float>& x) { float p = 0; for (size_t i = 1; i < x.size(); ++i) p = std::max(p, std::abs(x[i] - x[i - 1])); return p; }
bool isDelayed(const std::vector<float>& x, const std::vector<float>& y, size_t delay, float tolerance = 0.f)
{
    for (size_t i = delay; i < x.size(); ++i) if (! (std::abs(y[i] - x[i - delay]) <= tolerance)) return false;
    return true;
}
}

TEST_CASE("pitch: identity, params with ranges and defaults, latency 7 ms")
{
    Rig r;
    CHECK(r.n.getTypeId() == "pitch");
    CHECK(r.n.getParameters().size() == 2);
    struct P { const char* id; const char* name; double def; };
    for (auto& p : { P { "pitch", "Pitch", -1 }, P { "formant", "Formant", 0 } })
    {
        INFO(p.id);
        auto* a = r.n.apvts.getParameter(p.id);
        REQUIRE(a != nullptr);
        CHECK(a->getName(32) == p.name);
        CHECK(a->getLabel() == "st");
        CHECK_THAT(a->convertFrom0to1(0.f), WithinAbs(-3.0, 1e-5));
        CHECK_THAT(a->convertFrom0to1(1.f), WithinAbs(0.0, 1e-5));
        CHECK_THAT(a->convertFrom0to1(a->getDefaultValue()), WithinAbs(p.def, 1e-5));
        CHECK_THAT(a->getNormalisableRange().interval, WithinAbs(0.1, 1e-6));
        r.set(p.id, -9.f);
        CHECK(r.n.apvts.getRawParameterValue(p.id)->load() == -3.f);
    }
    for (auto [sr, latency] : { std::pair { 44100.0, 309 }, { 48000.0, 336 }, { 88200.0, 617 }, { 96000.0, 672 }, { 192000.0, 1344 } })
    {
        CHECK(Rig(sr).n.getLatencySamples() == latency);
    }
}

TEST_CASE("pitch: 0/0 is an exact 7 ms delay")
{
    for (auto& x : { noise(0.5f, 48000), voice(110, 1) })
    {
        Rig r;
        r.both(0, 0);
        CHECK(isDelayed(x, r.run(x), 336));
    }
}

TEST_CASE("pitch: output pitch is exact at every rate")
{
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (double f : { 75.0, 110.0, 220.0, 390.0 })
        {
            const auto x = voice(f, 1.5, sr);
            for (float pitch : { -1.f, -2.f, -3.f })
                for (float formant : { 0.f, -1.f, -3.f })
                {
                    Rig r(sr);
                    r.both(pitch, formant);
                    const double want = f * std::pow(2.0, pitch / 12.0);
                    const double got = f0Of(r.run(x), want * 0.8, want * 1.2, sr);
                    INFO(sr << " Hz rate, " << f << " Hz, pitch " << pitch << ", formant " << formant << ": got " << got);
                    CHECK(std::abs(1200.0 * std::log2(got / want)) < 5.0);
                }
        }
}

// A period estimate that is off by a fraction of a sample makes the two read heads overlap out of phase.
TEST_CASE("pitch: a steady vowel comes out clean whether or not its period is a whole number of samples")
{
    for (double f : { 90.0, 110.0, 150.0, 220.0, 390.0 })
        for (float pitch : { -1.f, -3.f })
        {
            Rig r;
            r.both(pitch, 0);
            const double snr = harmonicToRestDb(r.run(voice(f, 2)), f * std::pow(2.0, pitch / 12.0));
            INFO(f << " Hz, pitch " << pitch << ": " << snr << " dB");
            CHECK(snr > 30.0);
        }
}

// Until a grain sits on the glottal pulse the two heads overlap pulses that do not match.
TEST_CASE("pitch: a voice is clean as soon as it starts")
{
    for (int lag : { 600, 480 }) // output period in samples, so the autocorrelation needs no interpolation
    {
        const double f = 48000.0 / lag * std::pow(2.0, 2.0 / 12.0); // 90 and 112 Hz in
        std::vector<float> x(4800, 0.f);
        const auto v = voice(f, 0.5);
        x.insert(x.end(), v.begin(), v.end());
        Rig r;
        r.both(-2, 0);
        const auto y = r.run(x);
        const int from = 4800 + 336 + 1104; // 30 ms after the voice enters
        double cross = 0, a = 0, b = 0;
        for (int i = 0; i < 1920; ++i)
        {
            const double p = y[(size_t) (from + i)], q = y[(size_t) (from + i + lag)];
            cross += p * q; a += p * p; b += q * q;
        }
        const double c = cross / std::sqrt(a * b), hnr = 10.0 * std::log10(c / std::max(1.0 - c, 1e-6));
        INFO(f << " Hz: " << hnr << " dB harmonic to noise");
        CHECK(hnr > 32.0);
    }
}

// At Formant -3 the longest periods need more lookahead than there is, so a head reads one cycle earlier instead. Held back
// by read()'s clamp it would stand still for a moment in every grain, which is what this would hear.
TEST_CASE("pitch: a low voice stays clean at the deepest formant")
{
    for (double f : { 71.0, 75.0 })
        for (float pitch : { -1.f, -3.f })
        {
            Rig r;
            r.both(pitch, -3);
            const double snr = harmonicToRestDb(r.run(voice(f, 2)), f * std::pow(2.0, pitch / 12.0));
            INFO(f << " Hz, pitch " << pitch << ": " << snr << " dB");
            CHECK(snr > 35.0);
        }
}

// From 96 kHz up refine() compares every second sample, so its two interleaved rows have to be picked correctly.
TEST_CASE("pitch: a steady vowel comes out clean at 96 kHz")
{
    for (double f : { 150.0, 220.0, 390.0 })
    {
        Rig r(96000.0);
        r.both(-2, 0);
        const double snr = harmonicToRestDb(r.run(voice(f, 2, 96000.0)), f * std::pow(2.0, -2.0 / 12.0), 96000.0);
        INFO(f << " Hz: " << snr << " dB");
        CHECK(snr > 30.0);
    }
}

// Where a loudness swell comes out tells how late a voiced sound is: the latency, not a pitch period more.
TEST_CASE("pitch: a voiced sound comes out as late as the reported latency")
{
    auto swellPhase = [](const std::vector<float>& v)
    {
        std::complex<double> sum;
        for (int i = 48000; i < 96000; ++i) sum += std::pow((double) v[(size_t) i], 2) * std::polar(1.0, -2.0 * kPi * 4.0 * i / 48000.0);
        return sum;
    };
    for (double f : { 110.0, 220.0 })
        for (float pitch : { -1.f, -3.f })
        {
            auto x = voice(f, 2);
            for (size_t i = 0; i < x.size(); ++i) x[i] *= (float) (0.5 - 0.5 * std::cos(2.0 * kPi * 4.0 * (double) i / 48000.0));
            Rig r;
            r.both(pitch, 0);
            const double delay = -std::arg(swellPhase(r.run(x)) / swellPhase(x)) * 48000.0 / (2.0 * kPi * 4.0);
            INFO(f << " Hz, pitch " << pitch << ": " << delay << " samples");
            CHECK(std::abs(delay - r.n.getLatencySamples()) < 48.0); // 1 ms
        }
}

TEST_CASE("pitch: formants follow only the Formant setting")
{
    const auto x = voice(110, 2);
    const double in = centroid(x, 110, 350, 2000);
    for (auto [pitch, formant] : { std::pair { -1.f, 0.f }, { -2.f, 0.f }, { -3.f, 0.f }, { -2.f, -1.f }, { -3.f, -3.f }, { 0.f, -2.f } })
    {
        Rig r;
        r.both(pitch, formant);
        const auto y = r.run(x);
        const double k = std::pow(2.0, formant / 12.0), f0 = 110.0 * std::pow(2.0, pitch / 12.0);
        const double moved = centroid(y, f0, 350 * k, 2000 * k) / in;
        INFO("pitch " << pitch << ", formant " << formant << ": formants moved by " << moved << ", level " << rmsDb(y, 48000) - rmsDb(x, 48000) << " dB");
        CHECK(std::abs(moved / k - 1.0) < 0.02);
        CHECK(std::abs(rmsDb(y, 48000) - rmsDb(x, 48000)) < 1.5);
    }
}

TEST_CASE("pitch: unvoiced noise is only delayed")
{
    const auto x = noise(0.5f, 96000);
    Rig r;
    r.both(-2, 0);
    CHECK(isDelayed(x, r.run(x), 336, 1e-6f));
}

// On hiss the two read heads of a formant shift are unrelated signals: a plain crossfade pulses once per grain.
TEST_CASE("pitch: a formant shift does not make hiss pulse or lose level")
{
    const auto x = noise(0.25f, 96000);
    for (float formant : { -1.f, -3.f })
    {
        Rig r;
        r.both(-2, formant);
        const auto y = r.run(x);
        double power[24] = {}; // over the 5 ms grain cycle, in 24 steps
        for (size_t i = 4800; i < y.size(); ++i) power[(i % 240) / 10] += (double) y[i] * y[i];
        const auto [lo, hi] = std::minmax_element(std::begin(power), std::end(power));
        INFO("formant " << formant << ": " << 10.0 * std::log10(*hi / *lo) << " dB over the cycle, level " << rmsDb(y, 4800) - rmsDb(x, 4800) << " dB");
        CHECK(10.0 * std::log10(*hi / *lo) < 1.5); // 3 dB uncompensated; the rest is interpolation loss near Nyquist
        CHECK(std::abs(rmsDb(y, 4800) - rmsDb(x, 4800)) < 1.5);
    }
}

TEST_CASE("pitch: mixed speech and moving sliders stay bounded and click-free")
{
    const auto vowel = voice(130, 6);
    const auto hiss = noise(0.05f, (int) vowel.size());
    std::vector<float> x(vowel.size());
    for (size_t i = 0; i < x.size(); ++i)
    {
        const size_t part = i / 9600, at = i % 9600; // 200 ms: voice, noise, silence
        const float fade = std::min(1.f, (float) std::min(at, 9599 - at) / 480.f);
        x[i] = fade * (part % 3 == 0 ? vowel[i] : part % 3 == 1 ? hiss[i] : 0.f);
    }
    Rig r;
    std::vector<float> y;
    for (size_t k = 0; k * 4800 < x.size(); ++k)
    {
        r.both(-(float) (k % 4), -(float) ((k / 4) % 4));
        const auto part = r.run({ x.begin() + (long) (k * 4800), x.begin() + (long) std::min(x.size(), (k + 1) * 4800) });
        y.insert(y.end(), part.begin(), part.end());
    }
    for (float v : y) REQUIRE(std::isfinite(v));
    CHECK(peakOf(y) <= 1.05f * peakOf(x));
    CHECK(stepOf(y) <= 1.2f * stepOf(x));
}

// The longest periods at the deepest settings read closest to the newest input; low rates have the least room.
TEST_CASE("pitch: the lowest voice at the deepest settings is click-free at low rates")
{
    for (double sr : { 8000.0, 11025.0, 16000.0, 22050.0, 44100.0, 48000.0, 192000.0 })
        for (double f : { 70.0, 71.0 })
        {
            const auto x = voice(f, 2, sr);
            Rig r(sr);
            r.both(-3, -3);
            const auto y = r.run(x);
            // the vowel starts on a pulse: skip that step, one latency in
            const std::vector<float> after(y.begin() + r.n.getLatencySamples() + 1, y.end());
            INFO(sr << " Hz rate, " << f << " Hz");
            CHECK(stepOf(after) <= 1.2f * stepOf(x));
        }
}

// A read past the newest sample wraps round the history buffer and fetches audio from 85 ms ago (at 48 kHz). So two runs
// that differ only in older hiss must come out the same. What reaches furthest is the look ahead at the fade out of a low
// voice into a formant-shifted hiss; 80 Hz and these lengths were found by taking the clamp in read() out.
TEST_CASE("pitch: never reads past its input")
{
    const std::vector<float> loud = noise(0.25f, 4800), quiet(4800, 0.f);
    for (int length : { 1800, 2040, 2280 })
    {
        std::vector<float> rest(1000, 0.f);
        const auto v = voice(80, length / 48000.0), hiss = noise(0.25f, 2000);
        rest.insert(rest.end(), v.begin(), v.end());
        rest.insert(rest.end(), hiss.begin(), hiss.end());
        auto run = [&](std::vector<float> x)
        {
            x.insert(x.end(), rest.begin(), rest.end());
            Rig r;
            r.both(-3, -3);
            const auto y = r.run(x);
            return std::vector<float>(y.begin() + 5800, y.end());
        };
        INFO(length << " samples of voice");
        CHECK(run(loud) == run(quiet));
    }
}

TEST_CASE("pitch: reset forgets the detector and the crossfade")
{
    const auto x = voice(110, 0.5);
    Rig fresh;
    fresh.both(-2, -1);
    const auto want = fresh.run(x);
    // 48440 samples: the same vowel ends in step with the start of x, so a leftover pitch history would carry straight on.
    // The loud constant would leave a spike in a half-filled ~12 kHz sample.
    for (const auto& before : { noise(0.25f, 48003), voice(110, 48440 / 48000.0), std::vector<float>(48003, 100.f) })
    {
        Rig r;
        r.both(-2, -1);
        r.run(before);
        r.n.reset();
        CHECK(r.run(x) == want);
    }
}

TEST_CASE("pitch: a voice below -70 dBFS is left alone")
{
    for (auto [level, shifted] : { std::pair { -73.0, false }, { -67.0, true } })
    {
        auto x = voice(110, 1);
        const float gain = (float) std::pow(10.0, (level - rmsDb(x, 0)) / 20.0);
        for (auto& v : x) v *= gain;
        Rig r;
        r.both(-2, 0);
        INFO(level << " dBFS");
        CHECK(isDelayed(x, r.run(x), 336, 1e-6f) != shifted);
    }
}

// Taking one mean off the whole detector window would leave what is newest sitting on a constant, which looks periodic.
TEST_CASE("pitch: a loud sound or a jump in offset just before does not turn quiet noise into a voice")
{
    for (float offset : { 0.f, 0.05f })
    {
        auto x = noise(0.0011f, 9600);
        for (size_t i = 0; i < 4800; ++i) x[i] = offset != 0.f ? x[i] + offset : x[i] * 200.f;
        Rig r;
        r.both(-2, 0);
        const auto y = r.run(x);
        INFO("offset " << offset);
        CHECK(isDelayed({ x.begin() + 5520, x.end() }, { y.begin() + 5520, y.end() }, 336, 1e-6f)); // 15 ms after it ended
    }
}

// A constant offset from a mic or interface repeats at every lag, so it must not count as a voice.
TEST_CASE("pitch: a DC offset does not turn quiet noise into a voice")
{
    auto x = noise(0.0011f, 96000); // -64 dBFS
    for (auto& v : x) v += 0.0005f;
    Rig r;
    r.both(-2, 0);
    CHECK(isDelayed(x, r.run(x), 336, 1e-6f));
}

TEST_CASE("pitch: a DC offset does not change what a formant shift does to quiet noise")
{
    for (float offset : { 0.0005f, 0.002f, 0.02f })
    {
        const auto hiss = noise(0.0011f, 96000);
        auto x = hiss;
        for (auto& v : x) v += offset;
        Rig r;
        r.both(-2, -1);
        auto y = r.run(x);
        double mean[24] = {}; // over the 5 ms grain cycle, in 24 steps
        for (size_t i = 0; i < y.size(); ++i)
        {
            y[i] -= offset;
            if (i >= 4800) mean[(i % 240) / 10] += y[i] / 3800.0;
        }
        const auto [lo, hi] = std::minmax_element(std::begin(mean), std::end(mean));
        INFO("offset " << offset << ": mean over the cycle " << *lo << " .. " << *hi << ", level " << rmsDb(y, 4800) - rmsDb(hiss, 4800) << " dB");
        CHECK(std::max(-*lo, *hi) < 1e-4); // the offset itself must not start to pulse
        CHECK(std::abs(rmsDb(y, 4800) - rmsDb(hiss, 4800)) < 1.2);
    }
}

TEST_CASE("pitch: block size does not matter, prepare and reset start over, silence is silent")
{
    const auto x = voice(110, 1);
    Rig a, b(48000.0, 512), c(48000.0, 1), d(48000.0, 4096);
    const auto out = a.run(x);
    CHECK_FALSE(isDelayed(x, out, 336));
    CHECK(b.run(x) == out);
    CHECK(c.run(x) == out);
    CHECK(d.run(x) == out);
    a.prepare();
    CHECK(a.run(x) == out);
    a.n.reset();
    CHECK(a.run(x) == out);
    const auto quiet = a.run(std::vector<float>(48000, 0.f));
    CHECK(std::all_of(quiet.begin() + 4800, quiet.end(), [](float v) { return v == 0.f; }));
}

TEST_CASE("pitch: a bad input sample acts as one silent sample")
{
    auto clean = voice(110, 1);
    clean[20000] = 0.f;
    Rig a;
    const auto want = a.run(clean);
    for (float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), 3e38f })
    {
        auto x = clean;
        x[20000] = bad;
        Rig b;
        INFO(bad);
        CHECK(b.run(x) == want);
    }
}

TEST_CASE("pitch: no allocations, incl. a pitch change and a reset")
{
    auto x = voice(110, 1);
    Rig r(48000.0, 64);
    juce::MidiBuffer m;
    auto* pitch = r.n.apvts.getRawParameterValue("pitch");
    float peak = 0.f;
    long allocations = 0;
    {
        allochook::NoAlloc g;
        for (size_t at = 0; at + 64 <= x.size(); at += 64)
        {
            if (at == 24000 - 24000 % 64) pitch->store(-3.f); // as the UI thread would; no listeners run here
            if (at == 36000 - 36000 % 64) { r.n.setBypassed(true); }
            if (at == 37440 - 37440 % 64) { r.n.setBypassed(false); } // the next block calls reset()
            float* ch[] = { x.data() + at };
            juce::AudioBuffer<float> b(ch, 1, 64);
            r.n.processBlock(b, m);
            peak = std::max(peak, b.getMagnitude(0, 64));
        }
        allocations = g.count();
    }
    CHECK(allocations == 0);
    CHECK(peak > 0.1f);
}

TEST_CASE("registry: builtIn creates pitch with display name Pitch Shift")
{
    auto& reg = NodeRegistry::builtIn();
    auto ids = reg.ids();
    CHECK(std::find(ids.begin(), ids.end(), juce::String("pitch")) != ids.end());
    CHECK(reg.displayName("pitch") == "Pitch Shift");
    auto n = reg.create("pitch");
    REQUIRE(n != nullptr);
    CHECK(n->getTypeId() == "pitch");
}
