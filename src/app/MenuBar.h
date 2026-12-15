#pragma once
#include <functional>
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

using ChoiceFn = std::function<void(int id, const juce::String& presetName)>;
// Items carry Item::action calling choose (presetName set for preset items); needed by showDropdownMenu.
juce::PopupMenu buildTrayPopupMenu(const std::vector<TrayItem>&, const ChoiceFn& choose);

// macOS menu bar icon; click shows the menu. Callbacks run on the message thread.
class MenuBar : public juce::SystemTrayIconComponent
{
public:
    MenuBar();
    std::function<TrayState()> getState;
    std::function<void(int id, const juce::String& presetName)> onChoice;
    void mouseDown(const juce::MouseEvent&) override;
};
}
