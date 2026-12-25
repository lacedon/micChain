#pragma once
#include <optional>
#include <memory>
#include <vector>
#include "engine/ChainController.h"
#include "ui/AddChainPanel.h"
#include "ui/EqCurveEditor.h"
#include "ui/HeaderBar.h"
#include "ui/Theme.h"

namespace micchain
{
// Body screen geometry shared by the Inspector and the AddChainPanel (REDESIGN_PLAN §4).
namespace body
{
constexpr int pad = 12, titleY = 12, titleH = 30, firstRowY = 62, rowGap = 8, rowH = 20, labelW = 110, controlX = 128;
// "MicChain:" (watermark) + " " + name (ink), 24 Bold at (12, 12). Nothing for an empty name.
void drawTitle(juce::Graphics&, const juce::String& name);
}

// The body editor for the selected sidebar item (REDESIGN_PLAN §4.2-4.5, 4.7). Title "MicChain: <name>" painted on top, then rows
// (label column x 12, control column x 128 .. right-12, from y 62; controls 8 px apart: pitch 28 for sliders, 26 for dropdowns).
// Node mode: one row per param. Float param -> Slider (+SliderAttachment), bool -> ToggleButton (+ButtonAttachment),
// choice -> ComboBox (+ComboBoxAttachment); each control has componentID == param id, with a Label (param name + units).
// "eq" nodes additionally get an EqCurveEditor above the generic controls. Param rows scroll in a Viewport; title + EQ stay fixed.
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

    // Input screen (§4.2): Microphone (fillMicPicker) + Listening Mode (listenItemLabels) + Error note. Replaces whatever is shown.
    void showInput(const HeaderBar::Model&);
    void setInputModel(const HeaderBar::Model&); // keeps the pickers in sync; never fires callbacks
    juce::ComboBox& micBox() { return micPicker; }
    juce::ComboBox& listenBox() { return listenPicker; }
    juce::String inputNote() const { return inNote.getText(); } // the Error: status (+ what to do if access is denied) or why Default cannot be used, else empty
    AccentButton& micSettingsButton() { return micSettings; }    // only with an Error: status while access is denied
    static inline const juce::URL micSettingsUrl { "x-apple.systempreferences:com.apple.preference.security?Privacy_Microphone" };
    std::function<void(juce::String)> onMicChanged;
    std::function<void(ListenMode)> onListenModeChanged;

    // Output screen (§4.5): Output, Channels, Buffer size, the note (0 px when empty), "Install BlackHole" + "?" (hidden when
    // m.blackHoleInstalled), a separator line, then the "Testing" group: Testing output, Testing level (hidden when monitor = None).
    // "?" help icons after the Channels, Buffer size and Testing output labels. Hidden rows take no space.
    void showOutput(const HeaderBar::Model&);
    void setOutputModel(const HeaderBar::Model&); // keeps the controls in sync; never fires callbacks
    void setOutputNote(const juce::String& s);
    juce::String outputNote() const { return note.getText(); }
    juce::ComboBox& outputBox() { return outPicker; }
    juce::ComboBox& channelBox() { return chPicker; }
    juce::ComboBox& monitorBox() { return monPicker; }
    juce::Slider& monitorLevel() { return monSlider; }
    juce::ComboBox& bufferBox() { return bufPicker; }
    int outputSeparatorY() const { return mode == Mode::output ? separatorY : -1; } // 1 px line at this y, -1 if none
    theme::HelpIcon& channelHelp() { return chHelp; }
    theme::HelpIcon& bufferHelp() { return bufHelp; }
    theme::HelpIcon& monitorHelp() { return monHelp; }
    AccentButton& blackHoleButton() { return bhButton; }
    theme::HelpIcon& blackHoleHelp() { return bhHelp; }
    juce::Label& outputNoteLabel() { return note; }
    static inline const juce::URL blackHoleUrl { "https://existential.audio/blackhole/" };
    std::function<bool(const juce::URL&)> openUrl = [](const juce::URL& u) { return u.launchInDefaultBrowser(); }; // tests replace it
    std::function<void(juce::String)> onSinkChanged;
    std::function<void(int)> onSinkChannelChanged; // 0-based first channel
    std::function<void(juce::String)> onMonitorChanged; // "" = None
    std::function<void(float)> onMonitorGainChanged;    // dB
    std::function<void(int)> onBufferSizeChanged;

    // External plugin screen (§4.3) and missing plugin screen (§4.7): title + painted text lines.
    void showPluginMessage(const juce::String& pluginName);
    void showMissing(const juce::String& tileName, const juce::String& reason); // tileName = "Missing: <plugin name>"
    AccentButton& retryButton() { return retry; }
    std::function<void()> onRetry;
    juce::String messageText() const;            // the painted lines joined by "\n", empty otherwise

    void setRegistry(const NodeRegistry* r) { registry = r; } // optional: display names for the title
    juce::String titleText() const { return titleName.isEmpty() ? juce::String() : "MicChain: " + titleName; } // empty with nothing shown
    void setController(ChainController*);        // nullptr detaches (does not clear)
    void showEntry(ChainController::EntryId);    // needs setController; unknown id -> clears
    ChainController::EntryId shownEntry() const; // invalidId if none

    int contentHeight() const { return panel.getHeight(); }
    int visibleHeight() const { return vp.getMaximumVisibleHeight(); }
    bool isScrollable() const { return contentHeight() > visibleHeight(); }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    enum class Mode { none, node, input, output, message };
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void clear(Mode);
    void addRowLabel(juce::Label&, const juce::String&);
    void fillListenPicker(const HeaderBar::Model&);
    struct Row
    {
        juce::Label label;
        std::unique_ptr<juce::Component> ctl;
        std::unique_ptr<juce::SliderParameterAttachment> sa;
        std::unique_ptr<juce::ButtonParameterAttachment> ba;
        std::unique_ptr<juce::ComboBoxParameterAttachment> ca;
    };
    struct Line { juce::String text; bool bold; std::optional<juce::Colour> colour; }; // nullopt = the theme's ink
    Mode mode = Mode::none;
    std::vector<std::unique_ptr<Row>> rows;
    std::vector<Line> lines;
    std::unique_ptr<EqCurveEditor> eq;
    juce::String titleName;
    juce::Label micLabel, listenLabel, inNote;
    juce::ComboBox micPicker, listenPicker;
    juce::StringArray micUids;
    juce::Label outLabel, chLabel, monLabel, levelLabel, bufLabel, note;
    juce::ComboBox outPicker, chPicker, monPicker, bufPicker;
    juce::Slider monSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::StringArray sinkUids, monitorUids;
    theme::HelpIcon chHelp, bufHelp, monHelp, bhHelp;
    AccentButton bhButton { "Install BlackHole" };
    AccentButton micSettings { "Open Microphone Settings" }; // input screen only
    AccentButton retry { "Try again" }; // missing plugin screen only
    int separatorY = -1;
    juce::Viewport vp;
    juce::Component panel;
    const NodeRegistry* registry = nullptr;
    NodeBase* current = nullptr;
    ChainController* controller = nullptr;
    ChainController::EntryId entry = ChainController::invalidId;
};
}
