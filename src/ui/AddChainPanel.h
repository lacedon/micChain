#pragma once
#include <optional>
#include <set>
#include "engine/NodeRegistry.h"
#include "ui/NodeCanvas.h"

namespace micchain
{
// Outlined list button (§4.6): 1 px ink border, radius 4, 12 Bold text 8 px from the left.
class OutlinedButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    void paintButton(juce::Graphics&, bool over, bool down) override;
};

// The Scan / Rescan action button: like "+ Add Chain" (accent fill, hover brighter, pressed darker without shadow; the
// parent paints theme::ctaShadow), busy (scanning) at 50% without shadow or hover. 12 Bold text 8 px from the left, radius 4.
// Busy instead of disabled: a disabled button loses the keyboard focus. Its onClick must do nothing then.
class AccentButton : public juce::TextButton
{
public:
    explicit AccentButton(const juce::String& text) : juce::TextButton(text) { setBusy(false); }
    void setBusy(bool b)
    {
        busy = b;
        setMouseCursor(b ? juce::MouseCursor::ParentCursor : juce::MouseCursor::PointingHandCursor); // the look and feel turns Normal into a hand
        repaint();
    }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    void buttonStateChanged() override { if (auto* p = getParentComponent()) p->repaint(getBounds().expanded(8)); }
    bool hasShadow() const { return !busy && !isDown(); }

private:
    bool busy = false;
};

// Add Chain screen (REDESIGN_PLAN §4.6): "MicChain: Add Chain", one "+ <name>" button per registry built-in, a "Plugins" heading,
// then the usable plugins (buildPluginMenuModel) in manufacturer groups that start collapsed (state kept while this panel lives).
// No plugins -> "No plugins found." + a Scan Plugins button; plugins known -> a small Rescan button next to the heading.
// A "?" help icon right after the heading explains where the plugins come from (pluginsHelpText).
// After a scan, and while failures are recorded, the result and the failed plugins' names are listed above the groups.
// The list below the title scrolls when it overflows.
class AddChainPanel : public juce::Component
{
public:
    AddChainPanel(const NodeRegistry&, const juce::KnownPluginList&);
    void refresh();                                  // follow the registry + plugin list (call when shown and after a scan); buttons that stay are kept, with their focus
    void setScanStatus(bool scanning, const juce::String& text); // scanning: button busy with `text`; done: tooltip = text, also shown
    std::function<void(const juce::String& typeId)> onAdd;
    std::function<void()> onScan;

    OutlinedButton* itemButton(const juce::String& text) const; // "+ Gain", "+ AUFilter"; nullptr if not shown
    juce::Button* groupButton(const juce::String& manufacturer) const;
    bool isExpanded(const juce::String& manufacturer) const { return expanded.count(manufacturer) > 0; }
    AccentButton& scanButton() { return scan; }
    theme::HelpIcon& pluginsHelp() { return help; }
    static juce::String pluginsHelpText();
    juce::Label& scanResult() { return result; }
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
    juce::String status; // the last finished scan's result line
    struct Content : juce::Component
    {
        AddChainPanel& owner;
        explicit Content(AddChainPanel& o) : owner(o) {}
        void paint(juce::Graphics&) override; // the Scan button's CTA shadow
    };
    // One ellipsised line of 16 px per text line: Label would wrap a long one over the next.
    // Hovering a line shows it whole in the tooltip.
    struct LinesLabel : juce::Label
    {
        void paint(juce::Graphics&) override;
        void mouseMove(const juce::MouseEvent&) override;
        void resized() override { cache.clear(); juce::Label::resized(); }
        void textWasChanged() override { cache.clear(); }
        std::vector<std::optional<juce::GlyphArrangement>> cache; // per line, shortened when first painted
    };
    juce::Label heading, noPlugins;
    LinesLabel result;
    theme::HelpIcon help;
    AccentButton scan { "Scan Plugins" };
    juce::Viewport vp;
    Content content { *this };
};
}
