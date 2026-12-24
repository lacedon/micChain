#pragma once
#include "NodeBase.h"
namespace micchain
{
// Stand-in for a plugin that can't be loaded: audio passes through; typeId and state tree are kept verbatim so saving loses nothing.
class PlaceholderNode : public NodeBase
{
public:
    explicit PlaceholderNode(const juce::String& typeId, const juce::String& reason = {}, const juce::String& pluginName = {});
    const juce::String& reason() const noexcept { return why; } // why the plugin could not be loaded
    const juce::String& pluginName() const noexcept { return name; } // from the known list; empty if not in it
    juce::String getTypeId() const override { return id; }
    bool isPlaceholder() const noexcept { return true; }
    juce::ValueTree getStateTree() override; // a copy of what setStateTree() received ("Placeholder" if none)
    bool setStateTree(const juce::ValueTree&) override; // accepts any valid tree, stored verbatim
protected:
    void processNode(juce::AudioBuffer<float>&) override {}
private:
    juce::String id, why, name; juce::ValueTree state;
};
}
