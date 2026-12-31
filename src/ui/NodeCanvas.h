#pragma once
#include <optional>
#include <map>
#include <memory>
#include <vector>
#include "engine/Meter.h"
#include "engine/PluginNode.h"
#include "ui/HeaderBar.h"
#include "ui/NodeTile.h"

namespace micchain
{
// Target (final) index when a dragged tile is dropped at y: index of the tile whose centre is closest to y
// (so above-first -> 0, below-last -> size-1; empty -> 0). tileBounds = node tiles in chain order, dragged tile included.
int dropIndexForY(int y, const std::vector<juce::Rectangle<int>>& tileBounds);

// Plugin list model (Add Chain screen): usable effects (isUsableEffect) grouped by manufacturer (groups sorted by manufacturer,
// empty -> "Other", entries sorted by name). typeId = "plugin:" + createIdentifierString().
struct PluginMenuEntry { juce::String label, typeId; };
struct PluginMenuGroup { juce::String manufacturer; std::vector<PluginMenuEntry> entries; };
std::vector<PluginMenuGroup> buildPluginMenuModel(const juce::KnownPluginList&);

// Bold key + regular value on one line (footer "Latency: 5.8ms" / "CPU: 2.8%"), with a tooltip.
class KeyValueView : public juce::Component, public juce::SettableTooltipClient
{
public:
    KeyValueView(juce::String k, bool right) : key(std::move(k)), alignRight(right) {}
    // c = nullopt: the theme's ink (follows theme changes); an explicit colour (the red over-budget latency) stays.
    void set(const juce::String& v, std::optional<juce::Colour> c = std::nullopt) { if (v != value || c != colour) { value = v; colour = c; repaint(); } }
    const juce::String& text() const { return value; }
    juce::Colour valueColour() const { return colour.value_or(juce::Colour(theme::current().ink)); }
    void paint(juce::Graphics& g) override { theme::drawKeyValue(g, getLocalBounds().toFloat(), key, value, colour, alignRight); }

private:
    juce::String key, value;
    std::optional<juce::Colour> colour;
    bool alignRight;
};

// Looks like a dropdown row but opens whatever onShowMenu shows (the preset PopupMenu); call hidePopup() when that menu closes
// so the "open" (pressed) look ends.
class MenuBox : public juce::ComboBox
{
public:
    std::function<void()> onShowMenu;
    void showPopup() override { if (onShowMenu) onShowMenu(); else hidePopup(); }
};

// "+ Add Chain" CTA (§5.6): accent fill, hover brighter, pressed darker without shadow (the shadow is painted by the parent).
class AddChainButton : public juce::Button
{
public:
    AddChainButton() : juce::Button("+ Add Chain") { setTitle("Add Chain"); setMouseCursor(juce::MouseCursor::PointingHandCursor); }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    void buttonStateChanged() override { if (auto* p = getParentComponent()) p->repaint(getBounds().expanded(8)); }
};

// The sidebar (REDESIGN_PLAN §3 / §5), 320 px wide, top to bottom: Input tile, "Processing is on" + Presets, the chain list
// (vertical Viewport, tiles 64 px at an 80 px pitch), "+ Add Chain", Output tile, footer Latency [?] / CPU.
// Selection: exactly one of Input (sourceEntryId), a node (its entry id), Output (sinkEntryId), Add Chain (addChainEntryId) or
// nothing (invalidId = Home). Every user selection fires onOpen(id); when the selected node is removed the selection clears and
// onOpen(invalidId) fires (back to Home).
class NodeCanvas : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    NodeCanvas(ChainController&, const NodeRegistry&);
    ~NodeCanvas() override;

    int numNodeTiles() const;                         // == controller.size()
    NodeTile* nodeTile(int index) const;              // nullptr if out of range
    NodeTile* tileForEntry(ChainController::EntryId) const;
    NodeTile* sourceTile() const;                     // "Input"
    NodeTile* sinkTile() const;                       // "Output"
    void dropTile(ChainController::EntryId, int yInList); // controller.move(id, dropIndexForY(...)) if the index differs

    // Live reorder: while a tile is dragged the others slide (~120 ms) to open a gap at the slot it would land in if dropped now
    // (the same dropIndexForY over the fixed slots that dropTile uses). Both are content (list) coordinates.
    int dragTargetIndex() const { return dragTarget; }          // -1 when no drag is in progress
    juce::Rectangle<int> dragGapBounds() const;                 // the target slot (tile-sized); empty when no drag
    void setAnimated(bool a) { animated = a; }                  // false: slides jump to their end (tests, snapshots)
    static constexpr float ghostAlpha = 0.5f; // landing ghost opacity
    // Landing ghost: the dragged tile at ghostAlpha drawn under the tiles, sliding with the gap; empty when no drag.
    // Equals dragGapBounds() once its slide ends (immediately if !animated).
    juce::Rectangle<int> dragGhostBounds() const;

    static constexpr ChainController::EntryId sourceEntryId = -100;   // reserved id: the Input tile
    static constexpr ChainController::EntryId sinkEntryId = -101;     // reserved id: the Output tile
    static constexpr ChainController::EntryId addChainEntryId = -102; // reserved id: "+ Add Chain"
    void setSourceName(const juce::String& micName);  // Input tile value; empty -> "No microphone"
    void setSinkName(const juce::String& deviceName); // Output tile value; empty -> "No output"
    // Mic/output names, Listening value, processing checkbox, footer. Never fires a callback.
    void setModel(const HeaderBar::Model&);
    void setOutputNote(const juce::String& note) { sink->setWarning(note); } // non-empty -> Output tile warning stroke
    void setLevelMeters(const Meter* input, const Meter* output) { inMeter = input; outMeter = output; } // engine meters (may be null)

    void setSelectedEntry(ChainController::EntryId); // invalidId clears; unknown id clears. Never fires onOpen. Scrolls the tile into view.
    ChainController::EntryId selectedEntry() const { return selected; }
    std::function<void(ChainController::EntryId)> onOpen;
    std::function<void()> onRebuilt;                  // after every change of the chain, when the tiles are up to date

    // -1 up, +1 down: moves the node, scrolls it into view, announces the result. False if nothing moved.
    // `focus` gives the tile the keyboard focus if it moves.
    bool moveBy(ChainController::EntryId, int delta, bool focus = false);
    std::function<void(NodeTile&)> focusTile = [](NodeTile& t) { t.focusEditFromKeyboard(); };
    std::function<void(const juce::String&)> announce = [](const juce::String& s)
    { juce::AccessibilityHandler::postAnnouncement(s, juce::AccessibilityHandler::AnnouncementPriority::high); };

    // Processing checkbox: checked = processed (= !rawCompare). User toggles (click or R) fire onProcessingChanged(processing).
    juce::ToggleButton processingToggle;
    std::function<void(bool)> onProcessingChanged;
    bool handleShortcut(const juce::KeyPress&);       // "R" toggles processing; Cmd+Up/Down moves the node whose tile has the
                                                      // keyboard focus, else the selected one. True if handled
    MenuBox presetsBox;                               // set presetsBox.onShowMenu; disable with setPresetsEnabled
    void setPresetsEnabled(bool);
    AddChainButton addButton;                         // click selects addChainEntryId
    KeyValueView latencyView { "Latency:", false }, cpuView { "CPU:", true }; // value red when over budget; tooltip = breakdown
    theme::HelpIcon latencyHelp;                      // "?" right after the latency value: what latency is (latencyHelpText)
    static juce::String latencyHelpText();
    juce::Viewport& chainView() { return list; }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct ListContent : juce::Component
    {
        NodeCanvas& owner;
        explicit ListContent(NodeCanvas& o) : owner(o) {}
        void paint(juce::Graphics&) override; // tile shadows + empty-state text
    };
    struct DragShadow : juce::Component { void paint(juce::Graphics&) override; };
    void select(ChainController::EntryId);            // user selection: setSelectedEntry + onOpen
    void layoutTiles();
    void layoutFooter();                              // latency view hugs its text; the help icon follows it
    void applySelection(ChainController::EntryId);    // setSelectedEntry without scrolling (rebuilds)
    void scrollTileIntoView(const NodeTile&);
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuild();
    void removeNode(ChainController::EntryId);        // keeps the keyboard ring going if the removed tile had it
    void dragMoved(NodeTile&, int centreY);
    int visualSlot(int index) const;                  // slot tile `index` shows in while the drag gap is open
    void slideTo(NodeTile&, int y);                   // animate (or jump, if !animated) to y; no restart if already headed there
    void tickSlides();

    ChainController& controller;
    const NodeRegistry& registry;
    const Meter *inMeter = nullptr, *outMeter = nullptr;
    ChainController::EntryId selected = ChainController::invalidId;
    std::unique_ptr<NodeTile> source, sink;
    std::vector<std::unique_ptr<NodeTile>> tiles;
    juce::Viewport list;
    ListContent content { *this };
    DragShadow dragShadow;
    int dragFrom = -1, dragTarget = -1;               // dragged tile's model index and its live landing index; -1 = no drag
    bool animated = true, moving = false;
    struct Slide { int fromY, toY; double startMs; };
    std::map<NodeTile*, Slide> slides;                // cleared by layoutTiles (before rebuild destroys tiles)
    Slide ghostSlide { 0, 0, 0.0 };                   // fromY/startMs of the ghost's slide to the gap (toY unused)
    juce::TimedCallback slideTimer { [this] { tickSlides(); } };
};
}
