#include "HeaderBar.h"
#include "nodes/ParamUnits.h"
namespace micchain
{
LatencyText formatLatency(const LatencyInputs& in) { return { juce::String(in.totalMs(), 1) + "ms", in.overBudget() }; }
juce::String latencyBreakdown(const LatencyInputs& in)
{
    return "Buffers 2 x " + juce::String(in.bufferSize) + " + input " + juce::String(in.inputDeviceLatency + in.inputSafetyOffset)
         + " + output " + juce::String(in.outputDeviceLatency + in.outputSafetyOffset) + " + chain " + juce::String(in.nodeLatencySamples)
         + " samples @ " + juce::String(in.sampleRate / 1000.0, 1) + " kHz";
}
juce::String formatCpu(double f) { return juce::String(f * 100.0, 1) + "%"; }
juce::String runningStatus(const juce::String& sinkName, const LatencyInputs& l, int wantedBuffer, bool bluetoothMonitor)
{
    return "Running: mic -> " + sinkName + ", " + juce::String(l.sampleRate / 1000.0, 1) + " kHz, buffer "
           + juce::String(l.bufferSize) + (l.bufferSize != wantedBuffer ? " (requested " + juce::String(wantedBuffer) + ")" : "")
           + " | computed >= " + juce::String(l.totalMs(), 2) + " ms (excludes aggregate drift-correction latency)"
           + (l.overBudget() ? " (OVER 10 ms)" : "")
           + (bluetoothMonitor ? " | Bluetooth monitor adds latency to the monitor path only" : "");
}
juce::StringArray outputWarnings(const HeaderBar::Model& m)
{
    juce::StringArray out;
    if (m.listenMode == ListenMode::Auto && !m.autoAvailable) out.add("Auto needs a virtual output like BlackHole - running as On");
    out.add(sinkWarning(m.devices, m.sinkUid, std::find(m.bluetoothUids.begin(), m.bluetoothUids.end(), m.sinkUid) != m.bluetoothUids.end()));
    out.removeEmptyStrings();
    return out;
}
std::array<ListenItem, 3> listenItemLabels(ListenMode mode, const juce::String& status, bool autoAvailable)
{
    std::array<ListenItem, 3> out { { { "Off" }, { "On" }, { "Auto" } } };
    if (mode == ListenMode::Off) out[0].label = "Off: microphone released";
    if (mode == ListenMode::On) out[1].label = status.startsWith("Running") ? juce::String("On: running") : "On: " + status;
    if (!autoAvailable) out[2] = { mode == ListenMode::Auto ? "Auto: needs a virtual output like BlackHole, running as On" : "Auto (needs a virtual output)", false };
    else if (mode == ListenMode::Auto) out[2].label = status;
    return out;
}
std::vector<mac::DeviceInfo> micCandidates(const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid)
{
    std::vector<mac::DeviceInfo> out;
    for (auto& d : all) if (d.numInputChannels > 0 && d.uid != sinkUid) out.push_back(d);
    return out;
}
juce::String listenTooltip(bool autoAvailable)
{
    const juce::String tip = "Off releases the microphone; On holds it; Auto holds it only while another app reads BlackHole.";
    return autoAvailable ? tip : "Auto needs a virtual output like BlackHole. " + tip;
}
std::vector<mac::DeviceInfo> monitorCandidates(const std::vector<mac::DeviceInfo>& all, const juce::String& micUid, const juce::String& sinkUid)
{
    std::vector<mac::DeviceInfo> out;
    for (auto& d : all) if (d.numOutputChannels > 0 && d.uid != micUid && d.uid != sinkUid) out.push_back(d);
    return out;
}
namespace
{
void fillBox(juce::ComboBox& box, const juce::StringArray& labels, int selected)
{
    juce::StringArray cur;
    for (int i = 0; i < box.getNumItems(); ++i) cur.add(box.getItemText(i));
    if (cur != labels)
    {
        box.clear(juce::dontSendNotification);
        for (int i = 0; i < labels.size(); ++i) box.addItem(labels[i], i + 1);
    }
    box.setSelectedItemIndex(selected, juce::dontSendNotification);
}
}
void fillDevicePicker(juce::ComboBox& box, juce::StringArray& uids, const std::vector<mac::DeviceInfo>& devs,
                      const std::vector<juce::String>& bt, const juce::String& selectedUid, bool withNone)
{
    juce::StringArray labels;
    uids.clear();
    if (withNone) { labels.add("None"); uids.add({}); }
    for (auto& d : devs)
    {
        uids.add(d.uid);
        labels.add(d.name + (std::find(bt.begin(), bt.end(), d.uid) != bt.end() ? " (Bluetooth)" : ""));
    }
    const auto i = uids.indexOf(selectedUid);
    fillBox(box, labels, withNone ? juce::jmax(0, i) : i);
}
void fillMicPicker(juce::ComboBox& box, juce::StringArray& uids, const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid,
                   const juce::String& micUid, const juce::String& defaultInputUid, bool followsDefault)
{
    juce::String defaultName = "no microphone";
    for (auto& d : all) if (d.uid == defaultInputUid) defaultName = d.name;
    juce::StringArray labels { "Default (" + defaultName + ")" };
    uids = { juce::String() };
    for (auto& d : micCandidates(all, sinkUid)) { uids.add(d.uid); labels.add(d.name); }
    fillBox(box, labels, followsDefault ? 0 : micUid.isEmpty() ? -1 : uids.indexOf(micUid));
    box.setTooltip(box.getText()); // a long name is cut off in the list
}
void fillChannelPicker(juce::ComboBox& box, const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid, int firstChannel)
{
    int n = 0;
    for (auto& d : all) if (d.uid == sinkUid) n = d.numOutputChannels;
    const auto labels = channelPairLabels(n);
    fillBox(box, labels, labels.isEmpty() ? -1 : juce::jlimit(0, labels.size() - 1, firstChannel / 2));
}
void muteOnNonNumericText(juce::Slider& s)
{
    // JUCE reads any other text as 0, which on this slider is the loudest level.
    s.valueFromTextFunction = [](const juce::String& text)
    {
        const auto n = text.trim().initialSectionContainingOnly("+-.0123456789");
        return isNumber(n) ? n.getDoubleValue() : -60.0;
    };
}
HeaderBar::HeaderBar()
{
    monitorSlider.setRange(-60.0, 0.0);
    muteOnNonNumericText(monitorSlider);
    monitorSlider.setTextValueSuffix(" dB"); monitorSlider.setNumDecimalPlacesToDisplay(0);
    bufferPicker.addItem("64", 1); bufferPicker.addItem("128", 2);
    outputPicker.setTitle("Output device"); channelPicker.setTitle("Output channels");
    outputPicker.onChange = [this] { const auto i = outputPicker.getSelectedItemIndex(); if (onSinkChanged && i >= 0 && i < sinkUids.size()) onSinkChanged(sinkUids[i]); };
    channelPicker.onChange = [this] { const auto i = channelPicker.getSelectedItemIndex(); if (onSinkChannelChanged && i >= 0) onSinkChannelChanged(i * 2); };
    micPicker.onChange = [this] { const auto i = micPicker.getSelectedItemIndex(); if (onMicChanged && i >= 0 && i < micUids.size()) onMicChanged(micUids[i]); };
    monitorPicker.onChange = [this] { const auto i = monitorPicker.getSelectedItemIndex(); if (onMonitorChanged && i >= 0 && i < monitorUids.size()) onMonitorChanged(monitorUids[i]); };
    monitorSlider.onValueChange = [this] { if (onMonitorGainChanged) onMonitorGainChanged((float) monitorSlider.getValue()); };
    bufferPicker.onChange = [this] { if (onBufferSizeChanged) onBufferSizeChanged(bufferPicker.getText().getIntValue()); };
    listenPicker.addItem("Off", 1); listenPicker.addItem("On", 2); listenPicker.addItem("Auto", 3);
    listenPicker.setTitle("Listen mode");
    listenPicker.setTooltip(listenTooltip(true));
    listenPicker.onChange = [this] { const auto id = listenPicker.getSelectedId(); if (onListenModeChanged && id >= 1) onListenModeChanged((ListenMode) (id - 1)); };
    for (auto* c : std::initializer_list<juce::Component*> { &micPicker, &outputPicker, &channelPicker, &monitorPicker, &bufferPicker, &monitorSlider, &listenPicker })
        addAndMakeVisible(*c);
    startTimerHz(4);
}
HeaderBar::~HeaderBar() = default;
void HeaderBar::setModel(const Model& m)
{
    lastModel = m;
    fillMicPicker(micPicker, micUids, m.devices, m.sinkUid, m.micUid, m.defaultInputUid, m.micFollowsDefault);
    fillDevicePicker(outputPicker, sinkUids, sinkCandidates(m.devices, m.micUid), m.bluetoothUids, m.sinkUid);
    fillChannelPicker(channelPicker, m.devices, m.sinkUid, m.sinkChannel);
    fillDevicePicker(monitorPicker, monitorUids, monitorCandidates(m.devices, m.micUid, m.sinkUid), m.bluetoothUids, m.monitorUid, true);
    monitorSlider.setValue(m.monitorGainDb, juce::dontSendNotification);
    bufferPicker.setSelectedItemIndex(m.bufferSize == 128 ? 1 : 0, juce::dontSendNotification);
    listenPicker.setItemEnabled(3, m.autoAvailable);
    listenPicker.setTooltip(listenTooltip(m.autoAvailable));
    listenPicker.setSelectedId((int) m.listenMode + 1, juce::dontSendNotification);
}
void HeaderBar::refresh() { if (pollModel) setModel(pollModel()); }
}
