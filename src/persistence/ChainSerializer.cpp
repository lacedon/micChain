#include "ChainSerializer.h"
#include "nodes/ParamUnits.h"
#include "platform/Text.h"
#include <utility>
#include <vector>
namespace micchain
{
juce::ValueTree toValueTree(const ChainController& c)
{
    juce::ValueTree root("MicChain"), chain("Chain");
    root.setProperty("version", 1, nullptr);
    // getStateTree() may run a message loop that edits the chain: save the nodes it has now, and keep them alive.
    const auto hold = c.holdGarbage();
    std::vector<std::pair<juce::String, NodeBase*>> nodes;
    for (int i = 0; i < c.size(); ++i) nodes.emplace_back(c.typeId(i), c.liveNode(c.entryId(i)));
    for (auto& [typeId, n] : nodes)
    {
        juce::ValueTree node("Node");
        node.setProperty("typeId", typeId, nullptr);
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

juce::String visibleText(const juce::String& text, int maxLength)
{
    juce::String out;
    juce::juce_wchar last = ' ', joiner = 0; // a joiner waits for something visible to follow it
    int length = 0; // counted here: the text can be millions of characters that are left out
    for (auto p = text.getCharPointer(); !p.isEmpty() && length < maxLength;)
    {
        auto c = p.getAndAdvance();
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        if (c == 0x200c || c == 0x200d) // they join emoji and shape words of some scripts
        {
            if (last != ' ') joiner = c;
            continue;
        }
        // Then three that look blank though they are letters or marks, and the emoji selector where it cannot pick an emoji.
        const bool picksEmoji = last > 127 || juce::CharacterFunctions::isDigit(last) || last == '#' || last == '*';
        if (platform::isInvisible(c) || c == 0x3164 || c == 0x34f || c == 0x2800 || (c == 0xfe0f && !picksEmoji)) continue;
        if (joiner != 0 && c != ' ') { out << joiner; ++length; }
        joiner = 0;
        out << c;
        last = c;
        ++length;
    }
    return out;
}

namespace
{
// The id comes from a file, and JUCE's text layout in the message can take seconds for one very long word (before JUCE 8.0.11
// some non-ASCII characters froze it). So it is cut short and only printable ASCII is kept (MicChain's own ids are ASCII).
// `anyScript`, for plugin names: other characters too, but none that hide or reorder text.
juce::String shown(const juce::String& id, bool anyScript)
{
    juce::String text;
    if (anyScript) text = visibleText(id, 61);
    else
        for (auto p = id.getCharPointer(); !p.isEmpty() && text.length() <= 60;)
        {
            const auto c = p.getAndAdvance();
            text << (c >= 32 && c <= 126 ? c : (juce::juce_wchar) '?');
        }
    if (text.trim().isEmpty()) return "a node without a name";
    return (text.length() > 60 ? text.substring(0, 57) + "..." : text).quoted();
}
}

juce::String shownList(const juce::StringArray& ids, bool anyScript)
{
    juce::StringArray names;
    for (auto& id : ids) names.add(shown(id, anyScript));
    const int more = names.size() - 10;
    if (more <= 0) return names.joinIntoString(", ");
    names.removeRange(10, more);
    return names.joinIntoString(", ") + " and " + juce::String(more) + " more";
}

juce::String unknownNodes(const ChainController& c, const juce::ValueTree& t)
{
    juce::StringArray ids; // duplicates go by the id itself: different ids can look the same once shortened
    for (auto node : t.getChildWithName("Chain"))
        if (const auto id = node["typeId"].toString(); !c.isKnownType(id)) ids.addIfNotAlreadyThere(id);
    return shownList(ids);
}

float savedMonitorGainDb(const juce::ValueTree& root)
{
    const auto text = root["monitorGainDb"].toString();
    return isNumber(text) ? juce::jlimit(-100.f, 0.f, text.getFloatValue()) : -100.f;
}
}
