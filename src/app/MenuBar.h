#pragma once
#include <vector>
#include <juce_gui_extra/juce_gui_extra.h>
#include "engine/DeviceDecision.h"

namespace micchain
{
struct TrayState
{
    ListenMode mode = ListenMode::Off;
    juce::String status;
    juce::StringArray presets;
    juce::String currentPreset;
    bool launchAtLogin = false;
    bool rawCompare = false;
    bool autoAvailable = true; // sink has inputs (see autoAvailable())
};

struct TrayItem
{
    juce::String label;
    int id = 0; // 0 = separator
    bool ticked = false, enabled = true;
    std::vector<TrayItem> children;
};

namespace TrayId { enum { open = 1, login, quit, rawCompare, listenOff = 10, listenOn, listenAuto, presetBase = 100 }; } // preset i has id presetBase + i

std::vector<TrayItem> buildTrayMenuModel(const TrayState&);
}
