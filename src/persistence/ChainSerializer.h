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
float savedMonitorGainDb(const juce::ValueTree& root); // -100 (muted) .. 0; muted if missing or not a number
}
