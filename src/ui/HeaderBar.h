#pragma once
#include <algorithm>
#include <functional>
#include <vector>
#include <juce_gui_basics/juce_gui_basics.h>
#include "engine/DeviceDecision.h"
#include "engine/Latency.h"
#include "platform/mac/AggregateDevice.h"

namespace micchain
{
struct LatencyText { juce::String text; bool overBudget = false; };
// "Latency 5.8 ms" (1 decimal); overBudget = in.overBudget(). `in.nodeLatencySamples` must already hold the live chain's latency.
LatencyText formatLatency(const LatencyInputs& in);
// "CPU 0.3 %": cpu is the AudioDeviceManager::getCpuUsage() fraction (0..1) x 100, 1 decimal.
juce::String formatCpu(double cpuFraction);

// Input-capable devices except the sink, in device order (the mic picker list; shared by header and inspector).
std::vector<mac::DeviceInfo> micCandidates(const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid);
// Fills `box` with `devs` (Bluetooth ones suffixed " (Bluetooth)"; `withNone` = "None" first with an empty uid) and selects selectedUid
// (none -> first item). `uids` mirrors the items. Never fires onChange; leaves the box alone when nothing changed (keeps open popups).
void fillDevicePicker(juce::ComboBox& box, juce::StringArray& uids, const std::vector<mac::DeviceInfo>& devs,
                      const std::vector<juce::String>& bluetoothUids, const juce::String& selectedUid, bool withNone = false);
// Channel-pair items of the sink (channelPairLabels of its output channel count; unknown sink -> empty); selects the pair of firstChannel.
void fillChannelPicker(juce::ComboBox& box, const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid, int firstChannel);

// Header bar. Pure view: all app state comes in via Model, all user actions leave via callbacks.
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
        int sinkChannel = 0;                        // 0-based first channel of the output pair
        float monitorGainDb = -60.f;                // -60 = muted .. 0
        int bufferSize = 64;                        // 64 or 128
        LatencyInputs latency;                      // incl. nodeLatencySamples = live chain total
        double cpu = 0.0;                           // fraction
        juce::String status;
        bool rawCompare = false;                    // A/B: raw mic instead of the processed signal
        ListenMode listenMode = ListenMode::On;
        bool autoAvailable = true;                  // false greys the "Auto" item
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
    std::function<void(bool)> onRawCompareChanged;                    // user toggled A/B (button or shortcut)
    std::function<void(ListenMode)> onListenModeChanged;              // user picked a mode in listenPicker

    // Mic: input-capable, not the sink. Output: sinkCandidates (not the mic), Bluetooth suffixed; channelPicker: channel pairs of the sink.
    // Monitor: "None" first, then output-capable, not the mic, not the sink; Bluetooth ones get " (Bluetooth)". Buffer: items "64", "128". Latency tooltip = breakdown.
    juce::ComboBox micPicker, outputPicker, channelPicker, monitorPicker, bufferPicker;
    juce::ComboBox listenPicker;                    // items "Off","On","Auto" (ids 1..3 = ListenMode+1); accessible title "Listen mode"
    juce::Slider monitorSlider;                     // -60..0 dB
    juce::Label latencyLabel, cpuLabel, statusLabel;
    juce::TextButton abButton { "A/B: Processed" }; // toggle; orange when Raw
    // "R" without modifiers toggles A/B (the window forwards unhandled keys here); true if handled.
    bool handleShortcut(const juce::KeyPress& k)
    {
        if (k.getModifiers().isAnyModifierKeyDown() || k.getTextCharacter() != 'r') return false;
        abButton.setToggleState(!abButton.getToggleState(), juce::dontSendNotification);
        abButton.onClick(); // sync, unlike triggerClick()
        return true;
    }
    juce::TextButton presetsButton { "Presets" }, scanButton { "Scan Plugins" };

private:
    void timerCallback() override { refresh(); }
    void resized() override;
    Model lastModel;
    juce::StringArray micUids, sinkUids, monitorUids; // UIDs behind the picker items, by index
};
}
