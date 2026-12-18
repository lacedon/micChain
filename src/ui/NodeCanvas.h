#pragma once
#include <memory>
#include <vector>
#include "engine/PluginNode.h"
#include "ui/NodeTile.h"

namespace micchain
{
// Target (final) index when a dragged tile is dropped at x: index of the tile whose centre is closest to x
// (so before-first -> 0, after-last -> size-1; empty -> 0). tileBounds = node tiles in chain order, dragged tile included.
int dropIndexForX(int x, const std::vector<juce::Rectangle<int>>& tileBounds);

// "Plugins" submenu model: usable effects (isUsableEffect) grouped by manufacturer (groups sorted by manufacturer, empty -> "Unknown",
// entries sorted by name). typeId = "plugin:" + createIdentifierString().
struct PluginMenuEntry { juce::String label, typeId; };
struct PluginMenuGroup { juce::String manufacturer; std::vector<PluginMenuEntry> entries; };
std::vector<PluginMenuGroup> buildPluginMenuModel(const juce::KnownPluginList&);

// Row: [Mic] [+] tile [+] tile ... [+] [Output]. Always size()+1 plus buttons (slot i inserts at index i).
class NodeCanvas : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    NodeCanvas(ChainController&, const NodeRegistry&);
    ~NodeCanvas() override;

    int numNodeTiles() const;                         // == controller.size()
    NodeTile* nodeTile(int index) const;              // nullptr if out of range
    NodeTile* tileForEntry(ChainController::EntryId) const;
    NodeTile* sourceTile() const;                     // "Mic"
    NodeTile* sinkTile() const;                       // "Output"
    int numPlusButtons() const;
    juce::Button* plusButton(int slot) const;         // clicking it shows buildAddMenu() and calls insertFromMenu

    // Menu id of plugin item k (k = index in the flattened buildPluginMenuModel order) is pluginMenuBase + k.
    static constexpr int pluginMenuBase = 1000;
    void setKnownPlugins(const juce::KnownPluginList* l) { known = l; } // nullptr = no Plugins submenu
    // Built-ins as before + (when known list has usable effects) a "Plugins" submenu > manufacturer submenu > plugin items.
    juce::PopupMenu buildAddMenu() const;             // item i (result id i+1) = registry.displayName(ids()[i])
    void insertFromMenu(int slot, int menuResult);    // menuResult 0 (dismissed) / out of range: no-op; else controller.insert(slot, ids()[menuResult-1])
    void dropTile(ChainController::EntryId, int xInCanvas); // controller.move(id, dropIndexForX(...)) if index differs

    static constexpr ChainController::EntryId sourceEntryId = -100; // reserved id: the Mic tile
    void setSourceName(const juce::String& micName);  // Mic tile subtitle; empty -> "No microphone"

    static constexpr ChainController::EntryId sinkEntryId = -101;   // reserved id: the Output tile
    void setSinkName(const juce::String& deviceName); // Output tile subtitle; empty -> "No output"

    void setSelectedEntry(ChainController::EntryId); // invalidId clears; unknown id clears
    ChainController::EntryId selectedEntry() const { return selected; }

    std::function<void(ChainController::EntryId)> onOpen; // forwarded from tiles

    // Width needed for every slot at fixed tile width. Put the canvas in a juce::Viewport (horizontal bar only) and call
    // fitToViewport(): the canvas is then max(contentWidth, viewport width) wide, so it scrolls instead of squashing tiles.
    int contentWidth() const;
    void fitToViewport();                             // no-op without a parent Viewport (also called on every rebuild)

    void resized() override;

private:
    void scrollTileIntoView(const NodeTile&);
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuild();

    ChainController& controller;
    const NodeRegistry& registry;
    const juce::KnownPluginList* known = nullptr;
    ChainController::EntryId selected = ChainController::invalidId;
    std::unique_ptr<NodeTile> source, sink;
    std::vector<std::unique_ptr<NodeTile>> tiles;
    std::vector<std::unique_ptr<juce::TextButton>> plus;
};
}
