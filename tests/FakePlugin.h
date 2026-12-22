#pragma once
#include <juce_audio_processors/juce_audio_processors.h>

// Shared by PluginUiTests, AddChainTests and SnapshotTests.
namespace micchain::test
{
// Editor-less fake plugin -> PluginEditorWindow must fall back to GenericAudioProcessorEditor.
struct Fake : juce::AudioPluginInstance
{
    juce::String name;
    explicit Fake(juce::String n = "Fake") : juce::AudioPluginInstance(BusesProperties().withInput("In", juce::AudioChannelSet::mono(), true).withOutput("Out", juce::AudioChannelSet::mono(), true)), name(std::move(n)) {}
    void fillInPluginDescription(juce::PluginDescription& d) const override { d.name = name; d.pluginFormatName = "Fake"; d.fileOrIdentifier = "fake"; d.uniqueId = d.deprecatedUid = 7; }
    const juce::String getName() const override { return name; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 0; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
};

inline juce::PluginDescription desc(const juce::String& name, const juce::String& maker, bool instrument = false, int ins = 1)
{
    juce::PluginDescription d;
    d.name = name; d.manufacturerName = maker; d.pluginFormatName = "Fake"; d.fileOrIdentifier = name;
    d.uniqueId = d.deprecatedUid = name.hashCode(); d.isInstrument = instrument; d.numInputChannels = ins; d.numOutputChannels = 1;
    return d;
}
inline juce::String typeOf(const juce::PluginDescription& d) { return "plugin:" + d.createIdentifierString(); }

}
