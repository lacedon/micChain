#include "HeaderBar.h"
namespace micchain
{
LatencyText formatLatency(const LatencyInputs& in) { return { "Latency " + juce::String(in.totalMs(), 1) + " ms", in.overBudget() }; }
juce::String formatCpu(double f) { return "CPU " + juce::String(f * 100.0, 1) + " %"; }
std::vector<mac::DeviceInfo> micCandidates(const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid)
{
    std::vector<mac::DeviceInfo> out;
    for (auto& d : all) if (d.numInputChannels > 0 && d.uid != sinkUid) out.push_back(d);
    return out;
}
namespace
{
const juce::String listenTip = "Off releases the microphone; On holds it; Auto holds it only while another app reads BlackHole.";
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
void fillChannelPicker(juce::ComboBox& box, const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid, int firstChannel)
{
    int n = 0;
    for (auto& d : all) if (d.uid == sinkUid) n = d.numOutputChannels;
    const auto labels = channelPairLabels(n);
    fillBox(box, labels, labels.isEmpty() ? -1 : juce::jlimit(0, labels.size() - 1, firstChannel / 2));
}
HeaderBar::HeaderBar()
{
    monitorSlider.setRange(-60.0, 0.0);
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
    listenPicker.setTooltip(listenTip);
    listenPicker.onChange = [this] { const auto id = listenPicker.getSelectedId(); if (onListenModeChanged && id >= 1) onListenModeChanged((ListenMode) (id - 1)); };
    abButton.setClickingTogglesState(true);
    abButton.setTitle("Compare with raw microphone");
    abButton.setTooltip("Compare with raw microphone (R)");
    abButton.setColour(juce::TextButton::buttonOnColourId, juce::Colours::orange);
    abButton.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
    abButton.onClick = [this] { abButton.setButtonText(abButton.getToggleState() ? "A/B: Raw" : "A/B: Processed"); if (onRawCompareChanged) onRawCompareChanged(abButton.getToggleState()); };
    for (auto* c : std::initializer_list<juce::Component*> { &abButton, &micPicker, &outputPicker, &channelPicker, &monitorPicker, &bufferPicker, &monitorSlider, &latencyLabel, &cpuLabel, &statusLabel, &presetsButton, &scanButton, &listenPicker })
        addAndMakeVisible(*c);
    startTimerHz(4);
}
HeaderBar::~HeaderBar() = default;
void HeaderBar::setModel(const Model& m)
{
    lastModel = m;
    std::vector<mac::DeviceInfo> monitors;
    for (auto& d : m.devices) if (d.numOutputChannels > 0 && d.uid != m.micUid && d.uid != m.sinkUid) monitors.push_back(d);
    fillDevicePicker(micPicker, micUids, micCandidates(m.devices, m.sinkUid), {}, m.micUid);
    fillDevicePicker(outputPicker, sinkUids, sinkCandidates(m.devices, m.micUid), m.bluetoothUids, m.sinkUid);
    fillChannelPicker(channelPicker, m.devices, m.sinkUid, m.sinkChannel);
    fillDevicePicker(monitorPicker, monitorUids, monitors, m.bluetoothUids, m.monitorUid, true);
    monitorSlider.setValue(m.monitorGainDb, juce::dontSendNotification);
    bufferPicker.setSelectedItemIndex(m.bufferSize == 128 ? 1 : 0, juce::dontSendNotification);
    const auto l = formatLatency(m.latency);
    latencyLabel.setText(l.text, juce::dontSendNotification);
    if (l.overBudget) latencyLabel.setColour(juce::Label::textColourId, juce::Colours::red);
    else latencyLabel.removeColour(juce::Label::textColourId);
    const auto& in = m.latency;
    latencyLabel.setTooltip("Buffers 2 x " + juce::String(in.bufferSize) + " + input " + juce::String(in.inputDeviceLatency + in.inputSafetyOffset)
                            + " + output " + juce::String(in.outputDeviceLatency + in.outputSafetyOffset) + " + chain " + juce::String(in.nodeLatencySamples)
                            + " samples @ " + juce::String(in.sampleRate / 1000.0, 1) + " kHz");
    cpuLabel.setText(formatCpu(m.cpu), juce::dontSendNotification);
    statusLabel.setText(m.status, juce::dontSendNotification);
    abButton.setToggleState(m.rawCompare, juce::dontSendNotification);
    abButton.setButtonText(m.rawCompare ? "A/B: Raw" : "A/B: Processed");
    listenPicker.setItemEnabled(3, m.autoAvailable);
    listenPicker.setTooltip(m.autoAvailable ? listenTip : "Auto needs a virtual output like BlackHole. " + listenTip);
    listenPicker.setSelectedId((int) m.listenMode + 1, juce::dontSendNotification);
}
void HeaderBar::refresh() { if (pollModel) setModel(pollModel()); }
void HeaderBar::resized()
{
    auto b = getLocalBounds().reduced(2);
    auto row1 = b.removeFromTop(b.getHeight() / 2), row2 = b;
    listenPicker.setBounds(row1.removeFromLeft(120).reduced(2));
    outputPicker.setBounds(row1.removeFromLeft(200).reduced(2));
    channelPicker.setBounds(row1.removeFromLeft(80).reduced(2));
    presetsButton.setBounds(row1.removeFromRight(90).reduced(2));
    scanButton.setBounds(row1.removeFromRight(120).reduced(2));
    statusLabel.setBounds(row1);
    micPicker.setBounds(row2.removeFromLeft(200).reduced(2));
    monitorPicker.setBounds(row2.removeFromLeft(200).reduced(2));
    monitorSlider.setBounds(row2.removeFromLeft(160).reduced(2));
    bufferPicker.setBounds(row2.removeFromLeft(70).reduced(2));
    latencyLabel.setBounds(row2.removeFromLeft(140));
    cpuLabel.setBounds(row2.removeFromLeft(100));
    abButton.setBounds(row2.removeFromRight(130).reduced(2));
}
}
