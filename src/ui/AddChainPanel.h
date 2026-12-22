#pragma once
#include <set>
#include "engine/NodeRegistry.h"
#include "ui/NodeCanvas.h"

namespace micchain
{
// Outlined list button (§4.6): 1 px ink border, radius 4, 12 Bold text 8 px from the left. Also the Scan / Rescan button.
class OutlinedButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    void paintButton(juce::Graphics&, bool over, bool down) override;
};

// Add Chain screen (REDESIGN_PLAN §4.6): "MicChain: Add Chain", one "+ <name>" button per registry built-in, a "Plugins" heading,
// then the usable plugins (buildPluginMenuModel) in manufacturer groups that start collapsed (state kept while this panel lives).
// No plugins -> "No plugins found." + a Scan Plugins button; plugins known -> a small Rescan button next to the heading.
// The list below the title scrolls when it overflows.
class AddChainPanel : public juce::Component
{
public:
    AddChainPanel(const NodeRegistry&, const juce::KnownPluginList&);
    void refresh();                                  // rebuild from the registry + plugin list (call when shown and after a scan)
    void setScanStatus(bool scanning, const juce::String& text); // scanning: button disabled with `text`; done: tooltip = text
    std::function<void(const juce::String& typeId)> onAdd;
    std::function<void()> onScan;

    OutlinedButton* itemButton(const juce::String& text) const; // "+ Gain", "+ AUFilter"; nullptr if not shown
    juce::Button* groupButton(const juce::String& manufacturer) const;
    bool isExpanded(const juce::String& manufacturer) const { return expanded.count(manufacturer) > 0; }
    OutlinedButton& scanButton() { return scan; }
    bool showsNoPlugins() const { return noPlugins.isVisible(); }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct GroupButton : juce::Button
    {
        bool open = false;
        explicit GroupButton(const juce::String& name) : juce::Button(name) {}
        void paintButton(juce::Graphics&, bool over, bool down) override;
    };
    const NodeRegistry& registry;
    const juce::KnownPluginList& plugins;
    std::set<juce::String> expanded;
    std::vector<std::unique_ptr<OutlinedButton>> items;   // built-ins, then plugin entries of open groups
    std::vector<std::pair<std::unique_ptr<GroupButton>, std::vector<OutlinedButton*>>> groups;
    size_t numBuiltIns = 0;
    bool scanning = false;
    juce::Label heading, noPlugins;
    OutlinedButton scan { "Scan Plugins" };
    juce::Viewport vp;
    juce::Component content;
};
}
