#include "NodeRegistry.h"
#include "nodes/BuiltInNodes.h"
namespace micchain
{
void NodeRegistry::registerNode(const juce::String& id, const juce::String& name, Factory f)
{
    for (auto& e : entries)
        if (e.id == id) { e.name = name; e.factory = std::move(f); return; }
    entries.push_back({ id, name, std::move(f) });
}
std::unique_ptr<NodeBase> NodeRegistry::create(const juce::String& id) const
{
    for (auto& e : entries) if (e.id == id) return e.factory();
    return fallback ? fallback(id) : nullptr;
}
juce::String NodeRegistry::displayName(const juce::String& id) const
{
    for (auto& e : entries) if (e.id == id) return e.name;
    return {};
}
std::vector<juce::String> NodeRegistry::ids() const
{
    std::vector<juce::String> r;
    for (auto& e : entries) r.push_back(e.id);
    return r;
}
NodeRegistry& NodeRegistry::builtIn()
{
    static NodeRegistry r = [] { NodeRegistry x; registerBuiltInNodes(x); return x; }(); // thread-safe, lazy
    return r;
}
}
