#pragma once
#include <algorithm>
#include <array>
#include <functional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/DeviceDecision.h"
#include "engine/Latency.h"
#include "platform/mac/AggregateDevice.h"

namespace micchain
{
struct LatencyText { juce::String text; bool overBudget = false; };
// "5.8ms" (1 decimal, the "Latency:" key is drawn separately); overBudget = in.overBudget(). `in.nodeLatencySamples` must already hold the live chain's latency.
LatencyText formatLatency(const LatencyInputs& in);
// "Buffers 2 x 64 + input .. + output .. + chain .. samples @ 48.0 kHz" (the latency tooltip).
juce::String latencyBreakdown(const LatencyInputs& in);
// "0.3%": cpu is the AudioDeviceManager::getCpuUsage() fraction (0..1) x 100, 1 decimal (the "CPU:" key is drawn separately).
juce::String formatCpu(double cpuFraction);
// "Running: mic -> BlackHole 2ch, 48.0 kHz, buffer 64 | computed >= 2.67 ms (...)", and notes if there are any.
juce::String runningStatus(const juce::String& sinkName, const LatencyInputs& in, int wantedBuffer, bool bluetoothMonitor);

// Listening Mode dropdown items Off / On / Auto (REDESIGN_PLAN §4.2): the current mode's item carries the live status, the others
// just the mode name. Auto is disabled (and says why) when !autoAvailable.
struct ListenItem { juce::String label; bool enabled = true; };
std::array<ListenItem, 3> listenItemLabels(ListenMode mode, const juce::String& status, bool autoAvailable);
// The Listening Mode dropdown tooltip (explains the modes; prefixed with why Auto is unavailable when !autoAvailable).
juce::String listenTooltip(bool autoAvailable);

// Input-capable devices except the sink, in device order (the mic picker list; shared by header and inspector).
std::vector<mac::DeviceInfo> micCandidates(const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid);
// Headphone monitor ("Testing output") candidates: output-capable, not the mic, not the sink.
std::vector<mac::DeviceInfo> monitorCandidates(const std::vector<mac::DeviceInfo>& all, const juce::String& micUid, const juce::String& sinkUid);
// Fills `box` with `devs` (Bluetooth ones suffixed " (Bluetooth)"; `withNone` = "None" first with an empty uid) and selects selectedUid
// (none -> first item). `uids` mirrors the items. Never fires onChange; leaves the box alone when nothing changed (keeps open popups).
void fillDevicePicker(juce::ComboBox& box, juce::StringArray& uids, const std::vector<mac::DeviceInfo>& devs,
                      const std::vector<juce::String>& bluetoothUids, const juce::String& selectedUid, bool withNone = false);
// The microphone list: "Default (<macOS input>)" with an empty uid, then micCandidates. A missing chosen mic selects nothing.
void fillMicPicker(juce::ComboBox& box, juce::StringArray& uids, const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid,
                   const juce::String& micUid, const juce::String& defaultInputUid, bool followsDefault);
// Channel-pair items of the sink (channelPairLabels of its output channel count; unknown sink -> empty); selects the pair of firstChannel.
void fillChannelPicker(juce::ComboBox& box, const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid, int firstChannel);
// For testing level sliders: typed text that does not start with a number mutes.
void muteOnNonNumericText(juce::Slider&);

// The app's model hub (no longer shown in the window; the sidebar = NodeCanvas, the body = Inspector). Main.cpp's pollModel builds the
// Model ~4 Hz (timer -> refresh) and the callbacks below are where user actions from every view end up.
// setModel() / refresh() update the controls WITHOUT firing any callback; only user changes fire them.
class HeaderBar : public juce::Component, private juce::Timer
{
public:
    struct Model
    {
        std::vector<mac::DeviceInfo> devices;       // all devices; the bar filters
        std::vector<juce::String> bluetoothUids;
        juce::String micUid, monitorUid;            // monitorUid empty = None
        juce::String sinkUid;                       // selected output device
        juce::String defaultInputUid;               // the macOS default input, named by the "Default" item
        bool micFollowsDefault = false;             // "Default" is selected; micUid stays the device really meant
        int sinkChannel = 0;                        // 0-based first channel of the output pair
        float monitorGainDb = -60.f;                // -60 = muted .. 0
        int bufferSize = 64;                        // 64 or 128
        LatencyInputs latency;                      // incl. nodeLatencySamples = live chain total
        double cpu = 0.0;                           // fraction
        juce::String status;
        bool rawCompare = false;                    // A/B: raw mic instead of the processed signal
        bool muted = false;                         // every output is silent
        ListenMode listenMode = ListenMode::On;
        bool autoAvailable = true;                  // false greys the "Auto" item
        bool blackHoleInstalled = true;             // false shows the Output screen's "Install BlackHole" button
        mac::MicAccess micAccess = mac::MicAccess::authorized; // denied: the Input screen offers the settings page
    };
    HeaderBar();
    ~HeaderBar() override;
    void setModel(const Model&);
    const std::vector<mac::DeviceInfo>& currentDevices() const { return lastModel.devices; }
    const Model& currentModel() const { return lastModel; }
    const juce::String& currentMicUid() const { return lastModel.micUid; }
    void refresh();                                 // calls pollModel (if set) then setModel; also called by the ~4 Hz timer

    std::function<Model()> pollModel;
    std::function<void(juce::String)> onMicChanged, onMonitorChanged; // UID; monitor "" = None
    std::function<void(juce::String)> onSinkChanged;                  // UID of the chosen output device
    std::function<void(int)> onSinkChannelChanged;                    // 0-based first channel of the chosen pair
    std::function<void(float)> onMonitorGainChanged;                  // dB
    std::function<void(int)> onBufferSizeChanged;
    std::function<void(bool)> onRawCompareChanged;                    // user toggled processing (sidebar checkbox or R): true = raw mic
    std::function<void(bool)> onMutedChanged;                         // user toggled the window's mute checkbox: true = mute
    std::function<void(ListenMode)> onListenModeChanged;              // user picked a mode in listenPicker

    // Mic: "Default" first, then input-capable, not the sink. Output: sinkCandidates (not the mic), Bluetooth suffixed; channelPicker: channel pairs of the sink.
    // Monitor: "None" first, then output-capable, not the mic, not the sink; Bluetooth ones get " (Bluetooth)". Buffer: items "64", "128". Latency tooltip = breakdown.
    juce::ComboBox micPicker, outputPicker, channelPicker, monitorPicker, bufferPicker;
    juce::ComboBox listenPicker;                    // items "Off","On","Auto" (ids 1..3 = ListenMode+1); accessible title "Listen mode"
    juce::Slider monitorSlider;                     // -60..0 dB

private:
    void timerCallback() override { refresh(); }
    Model lastModel;
    juce::StringArray micUids, sinkUids, monitorUids; // UIDs behind the picker items, by index
};
// What the window warns about for the chosen output, one text each; empty if nothing.
juce::StringArray outputWarnings(const HeaderBar::Model&);
}
