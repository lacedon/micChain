#include "ChainSerializer.h"
#include "nodes/ParamUnits.h"
namespace micchain
{
juce::ValueTree toValueTree(const ChainController& c)
{
    juce::ValueTree root("MicChain"), chain("Chain");
    root.setProperty("version", 1, nullptr);
    for (int i = 0; i < c.size(); ++i)
    {
        auto* n = c.liveNode(c.entryId(i));
        if (n == nullptr) continue;
        juce::ValueTree node("Node");
        node.setProperty("typeId", c.typeId(i), nullptr);
        node.setProperty("bypassed", n->isBypassed(), nullptr);
        node.addChild(n->getStateTree(), -1, nullptr);
        chain.addChild(node, -1, nullptr);
    }
    root.addChild(chain, -1, nullptr);
    return root;
}

bool restore(ChainController& c, const juce::ValueTree& t, juce::StringArray& warnings)
{
    if (!t.hasType("MicChain") || (int) t["version"] != 1) return false;
    auto chain = t.getChildWithName("Chain");
    if (!chain.isValid()) return false;
    std::vector<ChainController::EntrySpec> specs;
    for (auto node : chain)
    {
        ChainController::EntrySpec s;
        s.typeId = node["typeId"].toString();
        s.bypassed = (bool) node["bypassed"];
        if (!c.isKnownType(s.typeId)) { warnings.add("Skipped unknown node type: " + s.typeId); continue; }
        s.state = node.getChild(0).createCopy();
        for (auto p : s.state) // built-in nodes only: a plugin's saved state has no child trees
            if (!s.typeId.startsWith("plugin:") && p.hasProperty("value") && !isNumber(p["value"].toString()))
            {
                warnings.add("Node " + s.typeId + ": invalid value for " + p["id"].toString() + "; using the default");
                p.removeProperty("value", nullptr);
            }
        if (!s.state.isValid()) warnings.add("Node " + s.typeId + " has no saved state; using defaults");
        specs.push_back(std::move(s));
    }
    c.loadEntries(specs);
    return true;
}

juce::String unknownNodes(const ChainController& c, const juce::ValueTree& t)
{
    juce::StringArray names;
    for (auto node : t.getChildWithName("Chain"))
        if (const auto id = node["typeId"].toString(); !c.isKnownType(id)) names.addIfNotAlreadyThere(id.quoted());
    return names.joinIntoString(", ");
}

float savedMonitorGainDb(const juce::ValueTree& root)
{
    const auto text = root["monitorGainDb"].toString();
    return isNumber(text) ? juce::jlimit(-100.f, 0.f, text.getFloatValue()) : -100.f;
}
}
