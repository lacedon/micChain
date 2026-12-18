#include "ui/NodeTile.h"
#include "engine/PlaceholderNode.h"

namespace micchain
{
float meterLevelToProportion(float linearPeak)
{
    if (!(linearPeak > 0.f)) return 0.f;
    return juce::jlimit(0.f, 1.f, (juce::Decibels::gainToDecibels(linearPeak, -60.f) + 60.f) / 60.f);
}

NodeTile::NodeTile(ChainController::EntryId id, const juce::String& n, NodeBase* nd) : entryId(id), name(n), node(nd)
{
    setTitle(n);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    bypass.setComponentID("bypass");
    bypass.setButtonText("Bypass");
    bypass.setTitle("Bypass " + n);
    bypass.setTooltip("Disable this node (no processing, no latency)");
    bypass.onClick = [this] { if (onBypassChanged) onBypassChanged(entryId, bypass.getToggleState()); };
    remove.setComponentID("remove");
    remove.setButtonText(juce::String::fromUTF8("\xc3\x97"));
    remove.setTitle("Remove " + n);
    remove.setTooltip("Remove " + n);
    remove.onClick = [this] { if (onRemove) onRemove(entryId); };
    if (!isFixed()) { addAndMakeVisible(bypass); addAndMakeVisible(remove); }
    setNode(nd);
    updateMeters();
}

bool NodeTile::isMissing() const { return dynamic_cast<PlaceholderNode*>(node) != nullptr; }

void NodeTile::setSelected(bool s)
{
    if (selected == s) return;
    selected = s;
    setTitle(selected ? name + " (selected)" : name); // screen readers
    repaint();
}

void NodeTile::setNode(NodeBase* n)
{
    node = n;
    if (auto* p = dynamic_cast<PlaceholderNode*>(n)) setTooltip(p->reason());
}

void NodeTile::updateMeters()
{
    if (node == nullptr) return;
    bypass.setToggleState(node->isBypassed(), juce::dontSendNotification);
    inLevel = meterLevelToProportion(node->inputMeter.peak);
    outLevel = meterLevelToProportion(node->outputMeter.peak);
    grLevel = juce::jlimit(0.f, 1.f, node->gainReductionMeter.gainReduction.load() / 24.f);
    repaint();
}

void NodeTile::mouseDown(const juce::MouseEvent&) { dragStartX = getX(); }

void NodeTile::mouseDrag(const juce::MouseEvent& e)
{
    if (isFixed()) return;
    setTopLeftPosition(dragStartX + e.getDistanceFromDragStartX(), getY());
    toFront(false);
    if (onDragMoved) onDragMoved(*this, getBounds().getCentreX());
}

void NodeTile::mouseUp(const juce::MouseEvent& e)
{
    if (e.mouseWasDraggedSinceMouseDown()) { if (!isFixed() && onDropped) onDropped(*this, getBounds().getCentreX()); }
    else if (onOpen) onOpen(entryId); // fixed tiles only open when the owner wires onOpen (Mic)
}

void NodeTile::paint(juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced(1.f);
    g.setColour(juce::Colour(selected ? 0xff3a4150 : 0xff2b2f36));
    g.fillRoundedRectangle(r, 6.f);
    g.setColour(selected ? juce::Colour(0xff4aa3ff) : juce::Colour(0xff4a505a));
    g.drawRoundedRectangle(r, 6.f, selected ? 2.f : 1.f);
    g.setColour(isMissing() ? juce::Colours::indianred : isFixed() || !node || !node->isBypassed() ? juce::Colours::white : juce::Colours::grey);
    g.setFont(15.f);
    g.drawText(name, getLocalBounds().reduced(8, 0).withTrimmedTop(32).removeFromTop(24), juce::Justification::centredLeft, true);
    if (subtitleText.isNotEmpty())
    {
        g.setFont(12.f);
        g.setColour(juce::Colours::lightgrey);
        g.drawText(subtitleText, getLocalBounds().reduced(8, 0).withTrimmedTop(56).removeFromTop(20), juce::Justification::centredLeft, true);
    }
    if (node == nullptr) return;
    auto m = getLocalBounds().reduced(10).removeFromBottom(36);
    auto bar = [&](juce::Rectangle<int> b, float v, juce::Colour c)
    {
        g.setColour(juce::Colour(0xff15171b)); g.fillRect(b);
        g.setColour(c); g.fillRect(b.withWidth(juce::roundToInt(b.getWidth() * v)));
    };
    const int h = m.getHeight() / 3;
    bar(m.removeFromTop(h).reduced(0, 2), inLevel, juce::Colours::limegreen);
    bar(m.removeFromTop(h).reduced(0, 2), outLevel, juce::Colours::deepskyblue);
    bar(m.removeFromTop(h).reduced(0, 2), grLevel, juce::Colours::orange);
}

void NodeTile::resized()
{
    auto top = getLocalBounds().reduced(6).removeFromTop(24);
    remove.setBounds(top.removeFromRight(24));
    bypass.setBounds(top.removeFromRight(70));
}
}
