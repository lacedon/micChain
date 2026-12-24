#pragma once
#include <juce_core/juce_core.h>

namespace micchain
{
// Remembers across launches which plugin was inside its own load code when the process died. Message thread only.
// "plugin-loading.txt" names the plugin being loaded right now; still there at the next launch = that load never finished.
// "plugins-skipped.txt" lists the plugins not to load until allow() is called, one type id per line.
class PluginLoadGuard
{
public:
    explicit PluginLoadGuard(const juce::File& dir);
    const juce::String& unfinished() const noexcept { return last; } // the plugin the previous run died in; empty = none
    bool isSkipped(const juce::String& typeId) const { return skipped.contains(typeId); }
    void allow(const juce::String& typeId);
    // Pairs may nest: a plugin's code can run a message loop that loads another one. Deliberately not RAII: an exception
    // that escapes the plugin must leave the marker behind.
    void begin(const juce::String& typeId);
    void end();
private:
    void mark(const juce::String& typeId) const;
    bool saveSkipped() const;
    juce::File loadingFile, skippedFile;
    juce::StringArray skipped, running; // running: the loads in progress, innermost last
    juce::String last;
    bool unsaved = false; // the skip list on disk is stale, so the marker must keep naming `last`
};
}
