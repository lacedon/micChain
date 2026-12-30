#pragma once
#include <vector>
#include <optional>
#include <juce_gui_extra/juce_gui_extra.h>
#include "app/MuteShortcut.h"
#include "ui/Theme.h"

namespace micchain
{
struct TrayState
{
    juce::String status;
    juce::StringArray presets;
    juce::String currentPreset;
    juce::String updateLabel; // empty: no update item
    bool updateEnabled = false;
    bool saveFailing = false;
    bool muted = false;
    bool shortcutRefused = false; // the saved mute shortcut could not be registered at launch
};

struct TrayItem
{
    juce::String label;
    int id = 0; // 0 = separator
    bool ticked = false, enabled = true;
    std::vector<TrayItem> children;
};

namespace TrayId { enum { open = 1, quit, update, mute, presetBase = 100 }; } // preset i has id presetBase + i

std::vector<TrayItem> buildTrayMenuModel(const TrayState&);

// The items of the "Settings" menu bar item (a menu of its own, like Terminal's Shell): Theme > (Light / Dark / Auto, one ticked)
// Launch at Login, Mute Shortcut and the update items.
struct AppMenuState
{
    theme::ThemeMode themeMode = theme::ThemeMode::automatic;
    bool launchAtLogin = false;
    juce::String updateLabel; // empty: no update item
    bool updateEnabled = false, autoCheck = true;
    MuteShortcut muteShortcut = MuteShortcut::off; // what is registered
};
namespace AppMenuId { enum { theme = 200, themeLight, themeDark, themeAuto, login, update, checkUpdates, autoCheck, muteShortcut, muteOff, muteM, mute0, muteF13 }; }
std::vector<TrayItem> buildAppMenuModel(const AppMenuState&);
std::optional<theme::ThemeMode> themeModeForAppMenuId(int id); // nullopt for any id that is not one of the three theme items
std::optional<MuteShortcut> muteShortcutForAppMenuId(int id);  // nullopt for any id that is not one of the four shortcut items
}
