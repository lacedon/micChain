#pragma once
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
}
