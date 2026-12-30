#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// The preset file that is shared between computers (.json). No UI here.
// {"format": "MicChain preset", "version": 1, "name": ..., "plugins": [{"name", "manufacturer", "format", "version"}],
//  "chain": {"type": "Chain", "properties": {}, "children": [...]}} — `chain` is the tree of presets/<name>.xml, all values strings.
// A file is a stranger's input: everything is checked before a tree is built from it.
namespace micchain
{
struct ImportedPreset
{
    juce::String name, error; // error: a sentence about "it" (the file), for a message
    juce::ValueTree tree;     // a "MicChain" preset tree; valid only if error is empty
};
inline constexpr size_t maxPresetFileBytes = 64 * 1024 * 1024;

// No device settings, and no path outside the standard plug-in folders. A plugin's own state is opaque and copied as it is.
juce::String presetToJson(const juce::String& name, const juce::ValueTree& root);
ImportedPreset presetFromJson(const juce::MemoryBlock&);
// Reads no more than one byte over the limit. Nothing is parsed if `cancelled` says so after the reading.
ImportedPreset readPreset(juce::InputStream&, const std::function<bool()>& cancelled = {});

struct PresetPlugins { juce::StringArray used, missing; }; // names as they are in the file: shorten before showing them
// Points every plugin of an imported tree at this computer's copy from `known` (the user's scanned list). Loads nothing.
PresetPlugins matchPlugins(juce::ValueTree& root, const juce::KnownPluginList& known);
}
