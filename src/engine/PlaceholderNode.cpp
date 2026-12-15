#include "PlaceholderNode.h"
namespace micchain
{
PlaceholderNode::PlaceholderNode(const juce::String& t, const juce::String& r) : NodeBase({}), id(t), why(r) {}
juce::ValueTree PlaceholderNode::getStateTree() { return state.isValid() ? state : juce::ValueTree("Placeholder"); }
bool PlaceholderNode::setStateTree(const juce::ValueTree& t) { if (!t.isValid()) return false; state = t.createCopy(); return true; }
}
