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

    // Message thread. prepareToPlay on every node (mono/mono, sr, maxBlock) and preallocate scratch.
    void prepare(double sampleRate, int maxBlock);
    bool isPrepared() const noexcept;

    // RT-safe, in place, nodes in order. Requires prepare(); n <= maxBlock. Invalid samples become silence (Sanitise.h), even in an empty chain.
    void process(float* mono, int n) noexcept;

    int totalLatencySamples() const noexcept; // sum of non-bypassed nodes' getLatencySamples()
private:
    std::vector<std::unique_ptr<NodeBase>> nodes;
    bool prepared = false;
    juce::MidiBuffer midi; // always empty; kept so process() doesn't construct one
};
}
