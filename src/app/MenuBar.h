#pragma once
#include <vector>
#include <juce_gui_extra/juce_gui_extra.h>

namespace micchain
{
struct TrayState
{
    bool processing = false;
    juce::String status;
    juce::StringArray presets;
    juce::String currentPreset;
    bool launchAtLogin = false;
};

struct TrayItem
{
    juce::String label;
    int id = 0; // 0 = separator
    bool ticked = false, enabled = true;
    std::vector<TrayItem> children;
};

namespace TrayId { enum { processing = 1, open, login, quit, presetBase = 100 }; } // preset i has id presetBase + i

std::vector<TrayItem> buildTrayMenuModel(const TrayState&);
}
