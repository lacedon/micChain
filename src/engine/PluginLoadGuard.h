#pragma once
#include <juce_core/juce_core.h>

namespace micchain
{
// Why a skipped plugin is missing; the Missing screen picks its advice by it.
inline constexpr const char* skippedReason = "MicChain closed while this plugin was loading.";

// Remembers across launches which plugin was inside its own load code when the process died. Message thread only.
// "plugin-loading.txt" names the plugin being loaded right now; still there at the next launch = that load never finished.
// "plugins-skipped.txt" lists the plugins not to load until allow() is called, one type id per line.
// "plugins-unreported.txt" lists those of them no alert has named yet.
class PluginLoadGuard
{
public:
    explicit PluginLoadGuard(const juce::File& dir);
    // Skipped plugins no alert has named yet, oldest first; kept across launches until reported().
    const juce::StringArray& unreported() const noexcept { return pending; }
    void reported();
    bool isSkipped(const juce::String& typeId) const { return skipped.contains(typeId); }
    void allow(const juce::String& typeId);
    // Pairs may nest: a plugin's code can run a message loop that loads another one. Deliberately not RAII: an exception
    // that escapes the plugin must leave the marker behind.
    void begin(const juce::String& typeId);
    void end();
private:
    void mark(const juce::String& typeId) const;
    bool saveSkipped() const;
    static bool save(const juce::File&, const juce::StringArray& typeIds);
    juce::File loadingFile, skippedFile, unreportedFile;
    juce::StringArray skipped, pending, running; // running: the loads in progress, innermost last
    juce::String last;
    bool unsaved = false; // the skip list on disk is stale, so the marker must keep naming `last`
};
}
