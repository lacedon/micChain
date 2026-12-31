#include "engine/Chain.h"
#include "engine/Sanitise.h"
#include <utility>
namespace micchain
{
Chain::Chain(std::vector<std::unique_ptr<NodeBase>> n) : nodes(std::move(n)) {}
size_t Chain::size() const noexcept { return nodes.size(); }
NodeBase* Chain::node(size_t i) const noexcept { return i < nodes.size() ? nodes[i].get() : nullptr; }

void Chain::prepare(double sampleRate, int maxBlock)
{
    for (auto& n : nodes) n->prepare(sampleRate, maxBlock);
    latencies.clear();
    // At most 1 s: a plugin that reports nonsense must not hold up every later edit, nor overflow the sum.
    for (auto& n : nodes) latencies.push_back(juce::jlimit(0, (int) sampleRate, n->getLatencySamples()));
    silence = 0;
    silentStart();
    prepared = true;
}
bool Chain::isPrepared() const noexcept { return prepared; }

void Chain::process(float* mono, int n) noexcept
{
    sanitise(mono, n); // device input; each node then cleans its own output
    float* ch[1] = { mono };
    juce::AudioBuffer<float> buf(ch, 1, n); // non-owning view: no allocation
    for (auto& node : nodes) node->processBlock(buf, midi);
}

int Chain::silentStart() noexcept
{
    for (size_t i = 0; i < latencies.size(); ++i)
        if (!nodes[i]->isBypassed()) silence += std::exchange(latencies[i], 0);
    return silence;
}

int Chain::totalLatencySamples() const noexcept
{
    int sum = 0;
    for (auto& n : nodes) if (!n->isBypassed()) sum += n->getLatencySamples(); // bypass = no delay (toggling jumps the output in time: the node's crossfade covers it)
    return sum;
}
}
