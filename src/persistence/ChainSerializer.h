#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include "engine/ChainController.h"

namespace micchain
{
// Root "MicChain" (version=1, optional inputDeviceUid) > "Chain" > "Node"(typeId, bypassed) > apvts state tree (readable XML).
// shortcut: built-in nodes only; unknown typeIds (e.g. plugins) are skipped with a warning, placeholders come in the plugin milestone.
juce::ValueTree toValueTree(const ChainController&);
// Returns false if the tree is not a valid MicChain v1 tree (controller untouched). Otherwise loads via loadEntries (one rebuild).
bool restore(ChainController&, const juce::ValueTree&, juce::StringArray& warnings);
// At most `maxLength` characters of what can be seen in `text`: a tab or line break becomes a space, and a joiner stays only
// between two visible characters.
juce::String visibleText(const juce::String& text, int maxLength);
// Names from a file, made safe to show in a message (quoted, short, one line, at most 10). Printable ASCII only, unless
// `anyScript`: then what can be seen is kept.
juce::String shownList(const juce::StringArray& names, bool anyScript = false);
// The type ids restore() leaves out, made safe to show in a message (short, one line, at most 10); empty if none.
// Not for replaced values: those lose nothing usable.
juce::String unknownNodes(const ChainController&, const juce::ValueTree&);
float savedMonitorGainDb(const juce::ValueTree& root); // -100 (muted) .. 0; muted if missing or not a number
}
