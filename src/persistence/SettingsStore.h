#pragma once
#include <juce_core/juce_core.h>
#include "ui/Theme.h"

namespace micchain
{
// App-level settings in <baseDir>/settings.xml (separate from the chain autosave). Read on every call, so there is no state to
// keep in step. Launch at login is not stored here: the OS owns it (SMAppService).
class SettingsStore
{
public:
    explicit SettingsStore(juce::File baseDir) : base(std::move(baseDir)) {}
    juce::File file() const { return base.getChildFile("settings.xml"); }
    theme::ThemeMode themeMode() const; // automatic if the file is missing, corrupt or holds an unknown value
    bool setThemeMode(theme::ThemeMode); // false if the file cannot be written; other attributes of the file are kept
    bool autoCheckUpdates() const;        // true unless switched off
    bool setAutoCheckUpdates(bool);       // same rules as setThemeMode


private:
    bool set(const juce::String& key, const juce::String& value);
    juce::File base;
};
}
