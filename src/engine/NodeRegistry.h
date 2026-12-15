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
    // Fallback resolver for ids that aren't registered (used for "plugin:" ids). Never returns nullptr for a "plugin:" id
    // (unknown plugin -> PlaceholderNode). create() tries registered factories first, then the fallback.
    using Fallback = std::function<std::unique_ptr<NodeBase>(const juce::String& typeId)>;
    void setFallback(Fallback f) { fallback = std::move(f); }
    // True for registered ids, and (when a fallback is set) for any id starting with "plugin:".
    bool has(const juce::String& id) const { if (fallback && id.startsWith("plugin:")) return true; for (auto& e : entries) if (e.id == id) return true; return false; }
    juce::String displayName(const juce::String& id) const;         // empty if unknown
    std::vector<juce::String> ids() const;                          // registration order

    static NodeRegistry& builtIn(); // process-wide; filled with built-in nodes later (empty for now)

private:
    struct Entry { juce::String id, name; Factory factory; };
    std::vector<Entry> entries;
    Fallback fallback;
};
}
