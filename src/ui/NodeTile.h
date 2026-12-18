#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/ChainController.h"

namespace micchain
{
// dB scale -60..0 -> 0..1, clamped (0 / negative / NaN-free input -> 0).
float meterLevelToProportion(float linearPeak);

// One tile in the chain row. Fixed tiles (Mic / BlackHole) have entryId == invalidId, no node, and hide bypass/remove.
class NodeTile : public juce::Component, public juce::SettableTooltipClient
{
public:
    NodeTile(ChainController::EntryId id, const juce::String& displayName, NodeBase* node);

    ChainController::EntryId getEntryId() const { return entryId; }
    const juce::String& getDisplayName() const { return name; }
    void setNode(NodeBase* n); // live node changes on every rebuild
    // True for a PlaceholderNode (plugin that could not be loaded): name is "Missing: <plugin name>", greyed/red look, tooltip = reason().
    bool isMissing() const;
    void setSelected(bool);
    bool isSelected() const { return selected; }
    void setSubtitle(const juce::String& s) { subtitleText = s; setTooltip(s); repaint(); } // second line (Mic tile: device name); tooltip = full text
    const juce::String& subtitle() const { return subtitleText; }
    bool isFixed() const { return entryId == ChainController::invalidId; }

    juce::ToggleButton& bypassButton() { return bypass; }  // componentID "bypass"; syncs its toggle state from the node
    juce::TextButton& removeButton() { return remove; }    // componentID "remove"

    // Reads the node's meters (no-op for fixed tiles). Called by the canvas timer; also callable directly.
    void updateMeters();
    float inputLevel() const { return inLevel; }   // 0..1 via meterLevelToProportion(inputMeter.peak)
    float outputLevel() const { return outLevel; } // 0..1 via meterLevelToProportion(outputMeter.peak)
    float gainReductionLevel() const { return grLevel; } // 0..1, gainReduction dB / 24 clamped

    std::function<void(ChainController::EntryId)> onOpen;                   // mouseUp without drag
    std::function<void(ChainController::EntryId, bool)> onBypassChanged;    // bypass button clicked
    std::function<void(ChainController::EntryId)> onRemove;                 // remove button clicked
    std::function<void(NodeTile&, int xInParent)> onDragMoved;              // mouseDrag
    std::function<void(NodeTile&, int xInParent)> onDropped;                // mouseUp after a drag

    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    ChainController::EntryId entryId;
    juce::String name, subtitleText;
    NodeBase* node;
    juce::ToggleButton bypass;
    juce::TextButton remove;
    bool selected = false;
    int dragStartX = 0;
    float inLevel = 0.f, outLevel = 0.f, grLevel = 0.f;
};
}
