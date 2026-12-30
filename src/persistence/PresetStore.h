#pragma once
#include <juce_data_structures/juce_data_structures.h>

namespace micchain
{
// f ends up holding all of `data`, flushed to disk, or is left as it was. Creates the folder. Never waits to retry.
bool writeWhole(const juce::File& f, const void* data, size_t size);
enum class Written { all, nothing, part };
// For a file the user chose: writes into it (and into the target of a link) and touches nothing else. `nothing`: it is as it
// was, e.g. the disk has no room. `part`: it was emptied and is now incomplete.
Written writeInto(const juce::File& f, const void* data, size_t size);
// Copies `f` to <name>.bad-<timestamp>.xml beside it, once per content; `copy` gets the file that holds it.
// True also if there is no `f`; false if it could not be kept.
bool keepCopy(const juce::File& f, juce::File* copy = nullptr);
// JUCE also parses XML that was cut off: inside a closing tag it drops what follows, inside a tag it keeps the element.
bool isCut(const juce::String& xml);
// Damage in a plugin node of a preset tree for which the plugin would be left with its default settings.
bool hasDamagedPlugin(const juce::ValueTree& root);

class PresetStore
{
public:
    // Moves legacy to target unless target already has data. Never overwrites; legacy is kept if the move/copy fails.
    static bool migrateLegacyDir(const juce::File& legacy, const juce::File& target);
    explicit PresetStore(juce::File baseDir);
    static juce::File defaultBaseDir(); // ~/Library/Application Support/MicChain
    juce::File currentFile() const;     // base/current.xml
    juce::File presetsDir() const;      // base/presets

    // Name actually used on disk (illegal chars -> '_'); empty if the name is unusable (empty, leading '.' or '~', > 200 bytes).
    // Distinct names can collide ("a?b" vs "a*b"): saving then overwrites, so callers should confirm.
    static juce::String sanitizeName(const juce::String&);
    // Copies current.xml to current.bad-<timestamp>.xml; until that works, saveCurrent writes nothing. `copy` gets the file that holds it.
    bool backupCurrent(juce::File* copy = nullptr);
    bool saveCurrent(const juce::ValueTree&);
    bool isCurrentLocked() const { return unreadAtLaunch; } // current.xml is not written for the rest of the session
    juce::ValueTree loadCurrent();      // invalid tree if missing/corrupt. A file that exists but cannot be read is never saved over
    bool savePreset(const juce::String& name, const juce::ValueTree&); // false for empty/illegal names (e.g. "../x")
    juce::ValueTree loadPreset(const juce::String& name);
    bool deletePreset(const juce::String& name);
    juce::StringArray presetNames() const; // sorted, without ".xml"
    juce::String listedName(const juce::String& name) const; // as presetNames() has the preset saved under `name`; empty if there is none
private:
    juce::File base;
    bool backupPending = false, unreadAtLaunch = false; // either keeps saveCurrent from touching current.xml
};
}
