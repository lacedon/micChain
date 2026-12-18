#include "HeaderBar.h"
namespace micchain
{
LatencyText formatLatency(const LatencyInputs& in) { return { "Latency " + juce::String(in.totalMs(), 1) + " ms", in.overBudget() }; }
juce::String formatCpu(double f) { return "CPU " + juce::String(f * 100.0, 1) + " %"; }
std::vector<mac::DeviceInfo> micCandidates(const std::vector<mac::DeviceInfo>& all)
{
    std::vector<mac::DeviceInfo> out;
    for (auto& d : all) if (d.numInputChannels > 0 && !d.name.containsIgnoreCase("BlackHole")) out.push_back(d);
    return out;
}
HeaderBar::HeaderBar()
{
    monitorSlider.setRange(-60.0, 0.0);
    monitorSlider.setTextValueSuffix(" dB"); monitorSlider.setNumDecimalPlacesToDisplay(0);
    bufferPicker.addItem("64", 1); bufferPicker.addItem("128", 2);
    micPicker.onChange = [this] { const auto i = micPicker.getSelectedItemIndex(); if (onMicChanged && i >= 0 && i < micUids.size()) onMicChanged(micUids[i]); };
    monitorPicker.onChange = [this] { const auto i = monitorPicker.getSelectedItemIndex(); if (onMonitorChanged && i >= 0 && i < monitorUids.size()) onMonitorChanged(monitorUids[i]); };
    monitorSlider.onValueChange = [this] { if (onMonitorGainChanged) onMonitorGainChanged((float) monitorSlider.getValue()); };
    bufferPicker.onChange = [this] { if (onBufferSizeChanged) onBufferSizeChanged(bufferPicker.getText().getIntValue()); };
    listenPicker.addItem("Off", 1); listenPicker.addItem("On", 2); listenPicker.addItem("Auto", 3);
    listenPicker.setTitle("Listen mode");
    listenPicker.setTooltip("Off releases the microphone; On holds it; Auto holds it only while another app reads BlackHole.");
    listenPicker.onChange = [this] { const auto id = listenPicker.getSelectedId(); if (onListenModeChanged && id >= 1) onListenModeChanged((ListenMode) (id - 1)); };
    for (auto* c : std::initializer_list<juce::Component*> { &micPicker, &monitorPicker, &bufferPicker, &monitorSlider, &latencyLabel, &cpuLabel, &statusLabel, &presetsButton, &scanButton, &listenPicker })
        addAndMakeVisible(*c);
    startTimerHz(4);
}
HeaderBar::~HeaderBar() = default;
void HeaderBar::setModel(const Model& m)
{
    lastModel = m;
    const auto isBlackHole = [](const mac::DeviceInfo& d) { return d.name.containsIgnoreCase("BlackHole"); };
    micUids.clear(); monitorUids.clear();
    micPicker.clear(juce::dontSendNotification); monitorPicker.clear(juce::dontSendNotification);
    monitorPicker.addItem("None", 1); monitorUids.add({});
    for (auto& d : micCandidates(m.devices)) { micUids.add(d.uid); micPicker.addItem(d.name, micUids.size()); }
    for (auto& d : m.devices)
    {
        if (isBlackHole(d)) continue;
        if (d.numOutputChannels > 0 && d.uid != m.micUid)
        {
            monitorUids.add(d.uid);
            monitorPicker.addItem(d.name + (m.bluetoothUids.end() != std::find(m.bluetoothUids.begin(), m.bluetoothUids.end(), d.uid) ? " (Bluetooth)" : ""), monitorUids.size());
        }
    }
    micPicker.setSelectedItemIndex(micUids.indexOf(m.micUid), juce::dontSendNotification);
    monitorPicker.setSelectedItemIndex(juce::jmax(0, monitorUids.indexOf(m.monitorUid)), juce::dontSendNotification);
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
    listenPicker.setSelectedId((int) m.listenMode + 1, juce::dontSendNotification);
}
void HeaderBar::refresh() { if (pollModel) setModel(pollModel()); }
void HeaderBar::resized()
{
    auto b = getLocalBounds().reduced(2);
    auto row1 = b.removeFromTop(b.getHeight() / 2), row2 = b;
    listenPicker.setBounds(row1.removeFromLeft(120).reduced(2));
    presetsButton.setBounds(row1.removeFromRight(90).reduced(2));
    scanButton.setBounds(row1.removeFromRight(120).reduced(2));
    statusLabel.setBounds(row1);
    micPicker.setBounds(row2.removeFromLeft(200).reduced(2));
    monitorPicker.setBounds(row2.removeFromLeft(200).reduced(2));
    monitorSlider.setBounds(row2.removeFromLeft(160).reduced(2));
    bufferPicker.setBounds(row2.removeFromLeft(70).reduced(2));
    latencyLabel.setBounds(row2.removeFromLeft(140));
    cpuLabel.setBounds(row2.removeFromLeft(100));
}
}
