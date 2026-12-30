#pragma once
#include <optional>
#include <juce_core/juce_core.h>
#include "app/MuteShortcut.h"
#include "ui/Theme.h"

namespace micchain
{
// App-level settings in <baseDir>/settings.xml (separate from the chain autosave). Read on every call, so there is no state to
// keep in step, except a mute state that could not be written. Launch at login is not stored here: the OS owns it (SMAppService).
// A file that is damaged is copied to settings.bad-*.xml before it is replaced; one that cannot be read is never replaced.
class SettingsStore
{
public:
    explicit SettingsStore(juce::File baseDir) : base(std::move(baseDir)) {}
    juce::File file() const { return base.getChildFile("settings.xml"); }
    theme::ThemeMode themeMode() const; // automatic if the file is missing, corrupt or holds an unknown value
    bool setThemeMode(theme::ThemeMode); // false if the file cannot be written; other attributes of the file are kept
    bool autoCheckUpdates() const;        // true unless switched off
    bool setAutoCheckUpdates(bool);       // same rules as setThemeMode
    bool muted() const;                   // false unless mute was left on
    bool setMuted(bool);                  // same rules as setThemeMode; if false, any later save writes it too
    juce::String problem() const;         // why mute is not being saved; empty while the next launch would get it right
    void retry();                         // writes a mute state that could not be written
    // For the launch: replaces a settings.xml that cannot be read with defaults, keeping a copy. What to tell the user; else empty.
    juce::String resetIfUnreadable();
    MuteShortcut muteShortcut() const;    // Control-Shift-Command-M if the file is missing, corrupt or holds an unknown value
    bool setMuteShortcut(MuteShortcut);   // same rules as setThemeMode


private:
    bool set(const juce::String& key, const juce::String& value);
    juce::File base;
    std::optional<bool> unsavedMute;
};
}
