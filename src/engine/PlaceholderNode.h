#pragma once
#include "NodeBase.h"
namespace micchain
{
// Stand-in for a plugin that can't be loaded: audio passes through; typeId and state tree are kept verbatim so saving loses nothing.
class PlaceholderNode : public NodeBase
{
public:
    explicit PlaceholderNode(const juce::String& typeId, const juce::String& reason = {});
    const juce::String& reason() const noexcept { return why; } // why the plugin could not be loaded
    juce::String getTypeId() const override { return id; }
    bool isPlaceholder() const noexcept { return true; }
    juce::ValueTree getStateTree() override; // exactly what setStateTree() received (invalid tree if none)
    bool setStateTree(const juce::ValueTree&) override; // accepts any valid tree, stored verbatim
protected:
    void processNode(juce::AudioBuffer<float>&) override {}
private:
    juce::String id, why; juce::ValueTree state;
};
}
