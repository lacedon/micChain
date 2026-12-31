#include "NodeBase.h"
#include "Sanitise.h"
#include <utility>
namespace micchain
{
NodeBase::NodeBase(juce::AudioProcessorValueTreeState::ParameterLayout layout)
    : juce::AudioProcessor(BusesProperties().withInput("In", juce::AudioChannelSet::mono(), true)
                                            .withOutput("Out", juce::AudioChannelSet::mono(), true)),
      apvts(*this, nullptr, "STATE", std::move(layout)) {}
void NodeBase::setBypassed(bool b) { bypassed.store(b); }
bool NodeBase::isBypassed() const noexcept { return bypassed.load(); }
void NodeBase::prepare(double sampleRate, int maxBlock)
{
    setPlayConfigDetails(1, 1, sampleRate, maxBlock);
    prepareToPlay(sampleRate, maxBlock);
    dry.assign((size_t) maxBlock, 0.f);
    fadeLength = juce::roundToInt(0.005 * sampleRate);
    stale = isBypassed();
    faded = stale ? 0 : fadeLength;
    warmUp = getLatencySamples();
}
void NodeBase::processBlock(juce::AudioBuffer<float>& buf, juce::MidiBuffer&)
{
    if (buf.getNumChannels() < 1) return;
    auto* x = buf.getWritePointer(0);
    const int n = buf.getNumSamples();
    inputMeter.update(x, n);
    const bool on = !isBypassed();
    if (!on && faded == 0)
    {
        stale = true;
        gainReductionMeter.gainReduction.store(0.f);
    }
    else
    {
        if (std::exchange(stale, false)) { reset(); warmUp = 0; }
        const bool fading = !on || faded < fadeLength;
        if (fading) std::copy(x, x + n, dry.begin());
        passedThrough = false;
        processNode(buf);
        sanitise(x, n); // the next node may keep a bad sample in its state forever
        if (passedThrough) faded = warmUp = 0; // fade in once it works
        else if (fading) crossfade(x, n, on);
    }
    outputMeter.update(x, n);
}
void NodeBase::crossfade(float* x, int n, bool on) noexcept
{
    const int latency = on ? getLatencySamples() : 0; // not before processNode(): a plugin's restart changes it
    for (int i = 0; i < n; ++i)
    {
        if (!on) faded = std::max(0, faded - 1);
        else if (warmUp < latency) ++warmUp;
        else faded = std::min(fadeLength, faded + 1);
        const float wet = (float) faded / (float) fadeLength;
        if (faded < fadeLength) x[i] = faded > 0 ? dry[(size_t) i] * (1.f - wet) + x[i] * wet : dry[(size_t) i]; // exact at both ends
    }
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
