#pragma once
#include <vector>
#include <optional>
#include <juce_gui_extra/juce_gui_extra.h>
#include "ui/Theme.h"

namespace micchain
{
struct TrayState
{
    juce::String status;
    juce::StringArray presets;
    juce::String currentPreset;
};

struct TrayItem
{
    juce::String label;
    int id = 0; // 0 = separator
    bool ticked = false, enabled = true;
    std::vector<TrayItem> children;
};

namespace TrayId { enum { open = 1, quit, presetBase = 100 }; } // preset i has id presetBase + i

std::vector<TrayItem> buildTrayMenuModel(const TrayState&);

// The settings in the macOS app menu (next to the Apple menu), all under one "Settings" item so they are easy to find:
// Settings > Theme > (Light / Dark / Auto, one ticked), and Settings > Launch at Login.
struct AppMenuState
{
    theme::ThemeMode themeMode = theme::ThemeMode::automatic;
    bool launchAtLogin = false;
};
namespace AppMenuId { enum { theme = 200, themeLight, themeDark, themeAuto, login, settings }; }
std::vector<TrayItem> buildAppMenuModel(const AppMenuState&);
std::optional<theme::ThemeMode> themeModeForAppMenuId(int id); // nullopt for any id that is not one of the three theme items
}
