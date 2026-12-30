#pragma once
#include <functional>
#include <memory>
#include <vector>
#include "app/MenuBar.h"

namespace micchain::mac
{
// Native NSStatusItem with an NSMenu attached directly, so macOS owns click and tracking.
// Both callbacks run on the main (message) thread; the menu is rebuilt from getState each time it opens.
class StatusItem
{
public:
    StatusItem(std::function<TrayState()> getState, std::function<void(int id, juce::String presetName)> onChoice);
    ~StatusItem();
    void setMuted(bool muted); // the icon, tooltip and accessibility title

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Builds the NSMenu for `model` and describes it, one line per item: "-" separator, label + " [on]" / " [disabled]",
// submenu children indented by two spaces. Needs no status bar, so it is testable headless.
juce::StringArray describeTrayMenu(const std::vector<TrayItem>& model);

// Dresses a button like the status item and describes it: "<SF Symbol> | <accessibility title>". Testable headless.
juce::String describeStatusButton(bool muted);
}
