#pragma once
#include <functional>
#include <memory>
#include <vector>
#include <juce_core/juce_core.h>
#include "NodeBase.h"

namespace micchain
{
class NodeRegistry
{
public:
    using Factory = std::function<std::unique_ptr<NodeBase>()>;

    // Duplicate id: the new factory/name REPLACES the old one; position in ids() is unchanged.
    void registerNode(const juce::String& id, const juce::String& displayName, Factory f);
    std::unique_ptr<NodeBase> create(const juce::String& id) const; // nullptr if unknown
    bool has(const juce::String& id) const { for (auto& e : entries) if (e.id == id) return true; return false; }
    juce::String displayName(const juce::String& id) const;         // empty if unknown
    std::vector<juce::String> ids() const;                          // registration order

    static NodeRegistry& builtIn(); // process-wide; filled with built-in nodes later (empty for now)

private:
    struct Entry { juce::String id, name; Factory factory; };
    std::vector<Entry> entries;
};
}
