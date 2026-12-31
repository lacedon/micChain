#pragma once
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/ChainController.h"
#include "ui/Theme.h"

namespace micchain
{
// dB scale -60..0 -> 0..1, clamped (0 / negative / NaN-free input -> 0).
float meterLevelToProportion(float linearPeak);

// 16 px icon button (remove, enabled checkbox) with a 2 px-padded hover/pressed background, or (column = true) the tile's edit
// column: 24 px icon, pressed fills the whole column (hover is painted by the tile). `off` = icon when toggled off.
class IconButton : public juce::Button
{
public:
    IconButton(theme::Icon on, theme::Icon off, bool column = false);
    void lookAndFeelChanged() override { onIcon = theme::icon(onId); offIcon = theme::icon(offId); } // icons carry the theme's ink
    explicit IconButton(theme::Icon i, bool column = false) : IconButton(i, i, column) {}
    bool hasRing() const { return ring; } // focused from the keyboard; the tile paints the ring
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;
    void focusFromKeyboard()
    {
        byKeyboard = true;
        grabKeyboardFocus();
        ring = hasKeyboardFocus(false); // it may have had the focus already (handed on by JUCE): no focusGained() then
        repaint();
    }
    // Space only with the ring: JUCE can hand the focus on to another tile's Remove unseen
    bool keyPressed(const juce::KeyPress& k) override { return (ring && theme::pressWithSpace(*this, k)) || juce::Button::keyPressed(k); }
    void mouseDown(const juce::MouseEvent& e) override { forgetKeyboardFocus(); juce::Button::mouseDown(e); }
    void forgetKeyboardFocus() { byKeyboard = ring = false; repaint(); } // the mouse took over
    void paintButton(juce::Graphics&, bool over, bool down) override;
    // hand while clickable; a disabled button (missing plugin's Enabled) keeps the arrow
    juce::MouseCursor getMouseCursor() override { return isEnabled() ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor; }

private:
    theme::Icon onId, offId;
    std::unique_ptr<juce::Drawable> onIcon, offIcon;
    bool column, ring = false, byKeyboard = false;
};

// A button for screen readers only: paints nothing, is no Tab stop, and leaves the mouse to the tile under it.
class AccessibleAction : public juce::Button
{
public:
    AccessibleAction() : juce::Button({})
    {
        setInterceptsMouseClicks(false, false);
        setWantsKeyboardFocus(false);
    }
    void paintButton(juce::Graphics&, bool, bool) override {}
};

// One sidebar tile (REDESIGN_PLAN §5.1 / §5.4 / §5.7). Kind::node tiles carry a chain entry; Kind::input / Kind::output are the fixed
// tiles (entryId == invalidId, no node, no handle/remove/enabled; their level comes from setLevel).
class NodeTile : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Kind { node, input, output };
    static constexpr int handleW = 28, editX = 260;

    NodeTile(ChainController::EntryId id, const juce::String& displayName, NodeBase* node, Kind = Kind::node);

    ChainController::EntryId getEntryId() const { return entryId; }
    const juce::String& getDisplayName() const { return name; }
    void setDisplayName(const juce::String&); // also the screen reader names and the remove tooltip; call setNode() after it
    Kind kind() const { return tileKind; }
    void setNode(NodeBase* n); // live node changes on every rebuild
    // True for a PlaceholderNode (plugin that could not be loaded): name is "Missing: <plugin name>" in danger, Enabled disabled,
    // tooltip = reason().
    bool isMissing() const;
    bool isBypassed() const { return bypassed; }
    void setSelected(bool);
    bool isSelected() const { return selected; }
    bool isFixed() const { return entryId == ChainController::invalidId; }

    // Fixed tiles. Line 1 value ("Input: <mic>" / "Output: <device>"); tooltip = full text unless an error/warning is set.
    void setSubtitle(const juce::String& s);
    const juce::String& subtitle() const { return subtitleText; }
    // Input line 2; non-empty error -> value in danger. Tooltip = mic name + "\n" + (error, else status) when one is set.
    void setListening(const juce::String& value, const juce::String& errorStatus = {}, const juce::String& status = {});
    const juce::String& listening() const { return listenText; }
    void setWarning(const juce::String& note); // Output: non-empty -> 1 px danger stroke, tooltip = note
    bool hasWarning() const { return warning.isNotEmpty(); }
    void setLevel(float level01);              // fixed tiles' meter (0..1)

    juce::Button& bypassButton() { return bypass; } // componentID "bypass"; toggle state = enabled = !bypassed (synced from the node)
    juce::Button& removeButton() { return remove; } // componentID "remove"
    juce::Button& editButton() { return edit; }     // componentID "edit"; click = onOpen
    juce::Button& moveUpButton() { return moveUp; } // screen readers only ("Move <name> up"); node tiles
    juce::Button& moveDownButton() { return moveDown; }
    void focusEditFromKeyboard() { edit.focusFromKeyboard(); }
    bool hasKeyboardRing() const { return bypass.hasRing() || remove.hasRing() || edit.hasRing(); } // focused from the keyboard

    // Reads the node's meters (no-op for fixed tiles). Called by the canvas timer; also callable directly.
    void updateMeters();
    float inputLevel() const { return inLevel; }   // 0..1 via meterLevelToProportion(inputMeter.peak); fixed tiles: setLevel
    float outputLevel() const { return outLevel; } // 0..1 via meterLevelToProportion(outputMeter.peak)
    float gainReductionLevel() const { return grLevel; } // 0..1, gainReduction dB / 24 clamped

    std::function<void(ChainController::EntryId)> onOpen;                   // click (not on handle/remove/enabled) or edit button
    std::function<void(ChainController::EntryId, bool)> onBypassChanged;    // enabled checkbox clicked: (id, bypassed)
    std::function<void(ChainController::EntryId)> onRemove;                 // remove button clicked
    std::function<void(ChainController::EntryId, int delta)> onMove;        // Move up (-1) / down (+1) action
    std::function<void(NodeTile&, int yInParent)> onDragMoved;              // handle drag; y = tile centre
    std::function<void(NodeTile&, int yInParent)> onDropped;                // mouseUp after a handle drag
    bool isDragging() const { return dragging; }

    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    juce::MouseCursor getMouseCursor() override;
    void paint(juce::Graphics&) override;
    // The tile as paintEntireComponent would draw it, minus the bypass fade (tile layer and children's 50% alpha); no state
    // changes, repaints or callbacks. For the canvas's landing ghost.
    void paintUnfaded(juce::Graphics&);
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    void lookAndFeelChanged() override { dots = theme::icon(theme::Icon::dragHandle); repaint(); }
    void updateTooltip();
    void applyBypassLook();
    ChainController::EntryId entryId;
    juce::String name, subtitleText, listenText, listenError, listenStatus, warning;
    NodeBase* node;
    Kind tileKind;
    IconButton bypass { theme::Icon::checkboxOn, theme::Icon::checkboxOff }, remove { theme::Icon::remove }, edit { theme::Icon::edit, true };
    AccessibleAction moveUp, moveDown; // over the drag handle
    std::unique_ptr<juce::Drawable> dots = theme::icon(theme::Icon::dragHandle);
    bool selected = false, bypassed = false, dragging = false, handleDown = false, unfaded = false;
    int grabY = 0; // mouse-down y within the tile
    float inLevel = 0.f, outLevel = 0.f, grLevel = 0.f;
};
}
