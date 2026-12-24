#include "NodeBase.h"
#include "Sanitise.h"
#include <utility>
namespace micchain
{
NodeBase::NodeBase(juce::AudioProcessorValueTreeState::ParameterLayout layout)
    : juce::AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::mono(), true)
                                            .withOutput("Out", juce::AudioChannelSet::mono(), true)),
      apvts(*this, nullptr, "STATE", std::move(layout)) {}
void NodeBase::setBypassed(bool b) noexcept { bypassed.store(b); }
bool NodeBase::isBypassed() const noexcept { return bypassed.load(); }
void NodeBase::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    if (buf.getNumChannels() < 1) return;
    inputMeter.update(buf.getReadPointer(0), buf.getNumSamples());
    if (isBypassed())
    {
        stale = true;
        gainReductionMeter.gainReduction.store(0.f);
    }
    else
    {
        if (std::exchange(stale, false)) reset();
        processNode(buf);
        sanitise(buf.getWritePointer(0), buf.getNumSamples()); // the next node may keep a bad sample in its state forever
    }
    outputMeter.update(buf.getReadPointer(0), buf.getNumSamples());
}
const juce::String NodeBase::getName() const { return getTypeId(); }
bool NodeBase::isBusesLayoutSupported(const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::mono()
        && l.getMainOutputChannelSet() == juce::AudioChannelSet::mono();
}
void NodeBase::getStateInformation(juce::MemoryBlock& dest)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary(*xml, dest);
}
void NodeBase::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(apvts.state.getType())) apvts.replaceState(juce::ValueTree::fromXml(*xml));
}
}
