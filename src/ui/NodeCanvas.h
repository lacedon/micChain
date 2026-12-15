#pragma once
#include <memory>
#include <vector>
#include "ui/NodeTile.h"

namespace micchain
{
// Target (final) index when a dragged tile is dropped at x: index of the tile whose centre is closest to x
// (so before-first -> 0, after-last -> size-1; empty -> 0). tileBounds = node tiles in chain order, dragged tile included.
int dropIndexForX(int x, const std::vector<juce::Rectangle<int>>& tileBounds);

// Row: [Mic] [+] tile [+] tile ... [+] [BlackHole]. Always size()+1 plus buttons (slot i inserts at index i).
class NodeCanvas : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    NodeCanvas(ChainController&, const NodeRegistry&);
    ~NodeCanvas() override;

    int numNodeTiles() const;                         // == controller.size()
    NodeTile* nodeTile(int index) const;              // nullptr if out of range
    NodeTile* tileForEntry(ChainController::EntryId) const;
    NodeTile* sourceTile() const;                     // "Mic"
    NodeTile* sinkTile() const;                       // "BlackHole"
    int numPlusButtons() const;
    juce::Button* plusButton(int slot) const;         // clicking it shows buildAddMenu() and calls insertFromMenu

    juce::PopupMenu buildAddMenu() const;             // item i (result id i+1) = registry.displayName(ids()[i])
    void insertFromMenu(int slot, int menuResult);    // menuResult 0 (dismissed) / out of range: no-op; else controller.insert(slot, ids()[menuResult-1])
    void dropTile(ChainController::EntryId, int xInCanvas); // controller.move(id, dropIndexForX(...)) if index differs

    std::function<void(ChainController::EntryId)> onOpen; // forwarded from tiles

    void resized() override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuild();

    ChainController& controller;
    const NodeRegistry& registry;
    std::unique_ptr<NodeTile> source, sink;
    std::vector<std::unique_ptr<NodeTile>> tiles;
    std::vector<std::unique_ptr<juce::TextButton>> plus;
};
}
