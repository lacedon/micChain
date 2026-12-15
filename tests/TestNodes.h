#pragma once
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>
#include "engine/NodeBase.h"

namespace micchain::test
{
inline juce::AudioProcessorValueTreeState::ParameterLayout oneParamLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID { "amount", 1 }, "Amount",
                                                      juce::NormalisableRange<float>(0.f, 10.f), 1.f));
    return l;
}

// Moved from NodeTests: doubles the signal, counts calls.
struct DoubleNode : NodeBase
{
    DoubleNode() : NodeBase(oneParamLayout()) {}
    juce::String getTypeId() const override { return "test.double"; }
    void processNode(juce::AudioBuffer<float>& b) override { ++calls; b.applyGain(2.f); }
    int calls = 0;
};

// Live-instance accounting shared by Gain/Add nodes. Destruction thread is recorded so tests can prove
// nodes are never destroyed on the audio thread: set ownerThread to the main thread id before use.
struct Tracking
{
    static inline std::atomic<int> live { 0 };
    static inline std::atomic<int> destroyedElsewhere { 0 }; // destroyed on a thread != ownerThread
    static inline std::atomic<std::thread::id> ownerThread {};
    static void reset() { live = 0; destroyedElsewhere = 0; ownerThread = std::this_thread::get_id(); }
};

struct TrackedNode : NodeBase
{
    TrackedNode() : NodeBase(oneParamLayout()) { ++Tracking::live; }
    ~TrackedNode() override
    {
        --Tracking::live;
        if (std::this_thread::get_id() != Tracking::ownerThread.load()) ++Tracking::destroyedElsewhere;
    }
    void prepareToPlay(double sr, int block) override { preparedSr = sr; preparedBlock = block; ++prepareCalls; }
    double preparedSr = 0; int preparedBlock = 0; int prepareCalls = 0;
};

// y = x * gain
struct GainNode : TrackedNode
{
    explicit GainNode(float g) : gain(g) {}
    juce::String getTypeId() const override { return "test.gain"; }
    void processNode(juce::AudioBuffer<float>& b) override { b.applyGain(gain); }
    float gain;
};
// y = x + offset (does not commute with GainNode, so order is observable)
struct AddNode : TrackedNode
{
    explicit AddNode(float o) : offset(o) {}
    juce::String getTypeId() const override { return "test.add"; }
    void processNode(juce::AudioBuffer<float>& b) override
    {
        auto* d = b.getWritePointer(0);
        for (int i = 0; i < b.getNumSamples(); ++i) d[i] += offset;
    }
    float offset;
};
}
