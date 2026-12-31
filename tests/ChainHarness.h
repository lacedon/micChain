#pragma once
#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>
#include "TestNodes.h"
#include "engine/Chain.h"
#include "engine/Engine.h"

namespace micchain::test
{
constexpr int kBlock = 64;
constexpr double kSr = 48000.0;

inline std::unique_ptr<Chain> gains(std::initializer_list<float> gs)
{
    std::vector<std::unique_ptr<NodeBase>> v;
    for (float g : gs) v.push_back(std::make_unique<GainNode>(g));
    return std::make_unique<Chain>(std::move(v));
}

// One mono input (constant value), routed to output channel 1 (channel 0 stays silent).
struct Rig
{
    Engine e;
    std::vector<float> in, out0, out1;
    const float* inP[1];
    float* outP[2];
    explicit Rig(float dc = 1.f) : in(kBlock, dc), out0(kBlock), out1(kBlock)
    {
        inP[0] = in.data(); outP[0] = out0.data(); outP[1] = out1.data();
        e.setRouting(0, { 1 });
        e.prepare(kSr, kBlock);
    }
    void block()
    {
        juce::AudioIODeviceCallbackContext ctx;
        e.audioDeviceIOCallbackWithContext(inP, 1, outP, 2, kBlock, ctx);
    }
    void blocks(int n) { for (int i = 0; i < n; ++i) block(); }
};

inline void set(NodeBase& n, const juce::String& id, double plain)
{
    auto* p = n.apvts.getParameter(id);
    p->setValueNotifyingHost(p->convertTo0to1((float) plain));
}

inline std::unique_ptr<Chain> chainOf(std::unique_ptr<NodeBase> n)
{
    std::vector<std::unique_ptr<NodeBase>> v;
    v.push_back(std::move(n));
    return std::make_unique<Chain>(std::move(v));
}

// A sine (200 Hz) through a prepared chain, and everything that went in and came out.
struct Tone
{
    Chain& chain;
    double sr = kSr;
    int block = kBlock;
    double hz = 200.0;
    std::vector<float> in {}, out {};
    void run(int n)
    {
        for (int len; n > 0; n -= len)
        {
            len = std::min(n, block);
            const auto at = in.size();
            for (int i = 0; i < len; ++i) in.push_back(0.1f * (float) std::sin(juce::MathConstants<double>::twoPi * hz * (double) in.size() / sr));
            out.insert(out.end(), in.begin() + (std::ptrdiff_t) at, in.end());
            chain.process(out.data() + at, len);
        }
    }
};

// Largest difference between two neighbouring samples from x[from] on.
inline float steepest(const std::vector<float>& x, size_t from)
{
    float d = 0.f;
    for (size_t i = std::max<size_t>(from, 1); i < x.size(); ++i) d = std::max(d, std::abs(x[i] - x[i - 1]));
    return d;
}

// Largest sample from x[from] on, in dB.
inline float peakDb(const std::vector<float>& x, size_t from)
{
    float p = 0.f;
    for (size_t i = from; i < x.size(); ++i) p = std::max(p, std::abs(x[i]));
    return juce::Decibels::gainToDecibels(p, -200.f);
}

// How much steeper the sine gets in the 50 ms after a change than in the steady sound before or after it: 1 = no step.
// `change` gets 1 and 0 in turn, 20 times at different points of the wave; with moves > 1 it gets there in that many
// equal parts over 0.5 s, like a dragged slider.
inline float worstStep(Chain& c, const std::function<void(double)>& change, int moves = 1, double sr = kSr, int block = kBlock)
{
    Tone t { c, sr, block };
    const int ms50 = (int) (0.05 * sr);
    auto steady = [&] { t.run(8 * ms50); const auto from = t.out.size(); t.run(ms50); return steepest(t.out, from); };
    change(0.0);
    float before = steady(), worst = 0.f;
    for (int k = 0; k < 20; ++k)
    {
        t.run(1 + 7 * k % block);
        const auto from = t.out.size();
        for (int m = 1; m <= moves; ++m)
        {
            const double v = (double) m / moves;
            change(k % 2 == 0 ? v : 1.0 - v);
            if (m < moves) t.run(10 * ms50 / moves);
        }
        t.run(ms50);
        const float at = steepest(t.out, from), after = steady();
        worst = std::max(worst, at / std::max(before, after));
        before = after;
    }
    return worst;
}
}
