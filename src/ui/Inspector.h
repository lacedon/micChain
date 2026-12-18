#pragma once
#include <memory>
#include <vector>
#include "engine/ChainController.h"
#include "ui/EqCurveEditor.h"
#include "ui/HeaderBar.h"

namespace micchain
{
// Generic parameter panel for one node. Float param -> Slider (+SliderAttachment), bool -> ToggleButton (+ButtonAttachment),
// choice -> ComboBox (+ComboBoxAttachment); each control has componentID == param id, with a Label (param name + units).
// "eq" nodes additionally get an EqCurveEditor above the generic controls.
// Bind to a ChainController to survive structural rebuilds: showEntry(id) remembers the entry id and re-binds to
// controller.liveNode(id) on every controller change; if the entry disappears the inspector clears.
class Inspector : public juce::Component, private juce::ChangeListener
{
public:
    Inspector();
    ~Inspector() override;

    void setNode(NodeBase*);                     // nullptr clears (removes all controls)
    NodeBase* node() const;
    juce::Component* control(const juce::String& paramId) const; // child with componentID == paramId, else nullptr
    EqCurveEditor* eqEditor() const;             // non-null only while showing an "eq" node

    // Microphone panel (the Mic tile): picker over micCandidates(devices); user choice -> onMicChanged(uid). Replaces any node shown.
    void showMic(const std::vector<mac::DeviceInfo>& devices, const juce::String& micUid, const juce::String& sinkUid = {});
    void setMicModel(const std::vector<mac::DeviceInfo>& devices, const juce::String& micUid, const juce::String& sinkUid = {}); // keeps the picker in sync; never fires onMicChanged
    juce::ComboBox& micBox() { return micPicker; }
    std::function<void(juce::String)> onMicChanged;

    // Output panel (the Output tile): device + channel-pair pickers built from the header model (same helpers); note = warning text set from outside.
    void showOutput(const HeaderBar::Model&);
    void setOutputModel(const HeaderBar::Model&); // keeps the pickers in sync; never fires callbacks
    void setOutputNote(const juce::String& s) { note.setText(s, juce::dontSendNotification); }
    juce::String outputNote() const { return note.getText(); }
    juce::ComboBox& outputBox() { return outPicker; }
    juce::ComboBox& channelBox() { return chPicker; }
    std::function<void(juce::String)> onSinkChanged;
    std::function<void(int)> onSinkChannelChanged; // 0-based first channel

    void setRegistry(const NodeRegistry* r) { registry = r; } // optional: display names for the title
    juce::String titleText() const { return title.getText(); } // "Editing: <name>", empty with no node
    void setController(ChainController*);        // nullptr detaches (does not clear)
    void showEntry(ChainController::EntryId);    // needs setController; unknown id -> clears
    ChainController::EntryId shownEntry() const; // invalidId if none

    // Param rows are one column inside a vertical Viewport (the title and EQ curve stay fixed on top).
    int contentHeight() const { return panel.getHeight(); }
    int visibleHeight() const { return vp.getMaximumVisibleHeight(); }
    bool isScrollable() const { return contentHeight() > visibleHeight(); }

    void resized() override;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    struct Row
    {
        juce::Label label;
        std::unique_ptr<juce::Component> ctl;
        std::unique_ptr<juce::SliderParameterAttachment> sa;
        std::unique_ptr<juce::ButtonParameterAttachment> ba;
        std::unique_ptr<juce::ComboBoxParameterAttachment> ca;
    };
    std::vector<std::unique_ptr<Row>> rows;
    std::unique_ptr<EqCurveEditor> eq;
    juce::Label title;
    juce::ComboBox micPicker;
    juce::StringArray micUids;
    bool micMode = false, outMode = false;
    juce::ComboBox outPicker, chPicker;
    juce::StringArray sinkUids;
    juce::Label note;
    juce::Viewport vp;
    juce::Component panel;
    const NodeRegistry* registry = nullptr;
    NodeBase* current = nullptr;
    ChainController* controller = nullptr;
    ChainController::EntryId entry = ChainController::invalidId;
};
}
