#include "PlaceholderNode.h"
namespace micchain
{
PlaceholderNode::PlaceholderNode(const juce::String& t, const juce::String& r, const juce::String& n) : NodeBase({}), id(t), why(r), name(n) {}
juce::ValueTree PlaceholderNode::getStateTree() { return state.isValid() ? state.createCopy() : juce::ValueTree("Placeholder"); }
bool PlaceholderNode::setStateTree(const juce::ValueTree& t) { if (!t.isValid()) return false; state = t.createCopy(); return true; }
}
