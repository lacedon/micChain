#pragma once
#include <memory>
#include <vector>
#include "engine/NodeBase.h"

namespace micchain
{
// Ordered mono chain of nodes. Built on the message thread; once published to the Engine it is immutable
// (no node add/remove). process() is RT-safe after prepare().
class Chain
{
public:
    explicit Chain(std::vector<std::unique_ptr<NodeBase>> nodes);
    size_t size() const noexcept;
    NodeBase* node(size_t i) const noexcept;

    // Message thread. NodeBase::prepare() on every node.
    void prepare(double sampleRate, int maxBlock);
    bool isPrepared() const noexcept;

    // RT-safe, in place, nodes in order. Requires prepare(); n <= maxBlock. Invalid samples become silence (Sanitise.h), even in an empty chain.
    void process(float* mono, int n) noexcept;

    int totalLatencySamples() const noexcept; // sum of non-bypassed nodes' getLatencySamples()

    // Audio thread. How many samples from its first one the chain can be silent for: the latency of every node that has
    // been on since prepare(), at most 1 s each. A node switched on meanwhile counts too, because it hears the silence of
    // those before it.
    int silentStart() noexcept;
private:
    std::vector<std::unique_ptr<NodeBase>> nodes;
    bool prepared = false;
    std::vector<int> latencies; // at prepare(): a plugin's own value may change while the audio thread reads it. 0 = counted
    int silence = 0;
    juce::MidiBuffer midi; // always empty; kept so process() doesn't construct one
};
}
