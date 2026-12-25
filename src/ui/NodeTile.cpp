#include "ui/NodeTile.h"
#include "engine/PlaceholderNode.h"
#include <utility>

namespace micchain
{
float meterLevelToProportion(float linearPeak)
{
    if (!(linearPeak > 0.f)) return 0.f;
    return juce::jlimit(0.f, 1.f, (juce::Decibels::gainToDecibels(linearPeak, -60.f) + 60.f) / 60.f);
}

namespace
{
constexpr float nameW = 204.f; // name from x 32 to the icons at x 236
void fillEditColumn(juce::Graphics& g, juce::Rectangle<float> r)
{
    juce::Path p;
    p.addRoundedRectangle(r.getX(), r.getY(), r.getWidth(), r.getHeight(), theme::radius, theme::radius, false, true, false, true);
    g.fillPath(p);
}
}

IconButton::IconButton(theme::Icon on, theme::Icon off, bool col)
    : juce::Button({}), onId(on), offId(off), onIcon(theme::icon(on)), offIcon(theme::icon(off)), column(col) {}

void IconButton::focusGained(FocusChangeType cause)
{
    // "directly" also hands focus back when the window is activated, and on to a neighbour when a focused tile is removed:
    // only a button that was tabbed to (or focused by the shortcut) gets the ring then.
    if (cause != focusChangedDirectly) byKeyboard = cause == focusChangedByTabKey;
    ring = byKeyboard;
    juce::Button::focusGained(cause);
}

void IconButton::focusLost(FocusChangeType cause)
{
    ring = false;
    // Focus moved to another component: forget. None at all: the window was deactivated and will give it back.
    if (getCurrentlyFocusedComponent() != nullptr) byKeyboard = false;
    juce::Button::focusLost(cause);
}

void IconButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto b = getLocalBounds().toFloat();
    const float sz = column ? 24.f : 16.f;
    const auto ic = juce::Rectangle<float>(sz, sz).withCentre(b.getCentre());
    if (isEnabled() && (down || (over && !column))) // the column's hover is the tile's
    {
        g.setColour(juce::Colour(down ? theme::current().pressed : theme::current().hover));
        if (column) fillEditColumn(g, b);
        else g.fillRoundedRectangle(ic.expanded(2.f), theme::radius);
    }
    auto& d = getToggleState() || !getClickingTogglesState() ? onIcon : offIcon;
    // native viewBox size (drawWithin would scale the shapes' own bounds up to the box)
    if (d) d->draw(g, isEnabled() ? 1.f : theme::disabledAlpha, juce::AffineTransform::translation(ic.getX(), ic.getY()));
}

NodeTile::NodeTile(ChainController::EntryId id, const juce::String& n, NodeBase* nd, Kind k) : entryId(id), name(n), node(nd), tileKind(k)
{
    setTitle(n);
    setRepaintsOnMouseActivity(true);
    edit.setComponentID("edit");
    edit.setTitle("Edit " + n);
    edit.onClick = [this] { if (onOpen) onOpen(entryId); };
    edit.onStateChange = [this] { repaint(); }; // tile hover covers the edit column
    addAndMakeVisible(edit);
    if (!isFixed())
    {
        bypass.setComponentID("bypass");
        bypass.setClickingTogglesState(true);
        bypass.setToggleState(true, juce::dontSendNotification);
        bypass.setTitle("Enable " + n);
        bypass.setTooltip("Enable this node (unchecked = bypassed: no processing, no latency)");
        bypass.onClick = [this]
        {
            bypassed = !bypass.getToggleState();
            applyBypassLook();
            if (onBypassChanged) onBypassChanged(entryId, bypassed);
        };
        remove.setComponentID("remove");
        remove.setTitle("Remove " + n);
        remove.setTooltip("Remove " + n);
        remove.onClick = [this] { if (onRemove) onRemove(entryId); };
        moveUp.setTitle("Move " + n + " up");
        moveUp.onClick = [this] { if (onMove) onMove(entryId, -1); };
        moveDown.setTitle("Move " + n + " down");
        moveDown.onClick = [this] { if (onMove) onMove(entryId, 1); };
        for (auto* c : std::initializer_list<juce::Component*> { &moveUp, &moveDown, &bypass, &remove }) addAndMakeVisible(*c);
        for (auto* b : { &bypass, &remove }) b->onStateChange = [this] { repaint(); };
    }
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
    bypass.setEnabled(!isMissing());
    updateTooltip();
}

void NodeTile::updateTooltip()
{
    if (auto* p = dynamic_cast<PlaceholderNode*>(node)) setTooltip(p->reason());
    else if (tileKind == Kind::node)
        setTooltip(juce::GlyphArrangement::getStringWidth(theme::font(theme::fontLabel, true), name) > nameW ? name : juce::String());
    else if (warning.isNotEmpty()) setTooltip(warning);
    else if (tileKind == Kind::input && listenStatus.isNotEmpty()) setTooltip(subtitleText + "\n" + listenStatus);
    else setTooltip(subtitleText);
}

void NodeTile::setSubtitle(const juce::String& s) { subtitleText = s; updateTooltip(); repaint(); }
void NodeTile::setListening(const juce::String& v, const juce::String& err, const juce::String& status)
{
    listenText = v; listenError = err; listenStatus = err.isNotEmpty() ? err : status;
    updateTooltip(); repaint();
}
void NodeTile::setWarning(const juce::String& n) { warning = n; updateTooltip(); repaint(); }
void NodeTile::setLevel(float l) { inLevel = outLevel = juce::jlimit(0.f, 1.f, l); repaint(); }

void NodeTile::applyBypassLook()
{
    for (auto* c : std::initializer_list<juce::Component*> { &bypass, &remove, &edit }) c->setAlpha(bypassed ? 0.5f : 1.f);
    repaint();
}

void NodeTile::updateMeters()
{
    if (node == nullptr) return;
    if (bypassed != node->isBypassed()) { bypassed = node->isBypassed(); applyBypassLook(); }
    bypass.setToggleState(!bypassed, juce::dontSendNotification);
    const bool live = !isMissing();
    inLevel = live ? meterLevelToProportion(node->inputMeter.peak) : 0.f;
    outLevel = live ? meterLevelToProportion(node->outputMeter.peak) : 0.f;
    grLevel = live ? juce::jlimit(0.f, 1.f, node->gainReductionMeter.gainReduction.load() / 24.f) : 0.f;
    repaint();
}

juce::MouseCursor NodeTile::getMouseCursor()
{
    return !isFixed() && getMouseXYRelative().x < handleW ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::PointingHandCursor;
}

void NodeTile::mouseDown(const juce::MouseEvent& e)
{
    for (auto* b : { &bypass, &remove, &edit }) b->forgetKeyboardFocus();
    handleDown = !isFixed() && e.x < handleW;
    grabY = e.getMouseDownY();
}

void NodeTile::mouseDrag(const juce::MouseEvent& e)
{
    if (!handleDown || getParentComponent() == nullptr) return;
    dragging = true;
    const int maxY = juce::jmax(0, getParentHeight() - getHeight());
    // follow the mouse in the parent's coordinates, so an auto-scrolling viewport does not make the tile drift
    setTopLeftPosition(getX(), juce::jlimit(0, maxY, getY() + e.y - grabY));
    toFront(false);
    if (onDragMoved) onDragMoved(*this, getBounds().getCentreY());
}

void NodeTile::mouseUp(const juce::MouseEvent& e)
{
    const bool fromHandle = std::exchange(handleDown, false); // now: the callbacks below may destroy this tile
    if (dragging)
    {
        dragging = false;
        if (onDropped) onDropped(*this, getBounds().getCentreY());
    }
    else if (!fromHandle && !e.mouseWasDraggedSinceMouseDown() && onOpen) onOpen(entryId);
}

void NodeTile::paint(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    const bool faded = bypassed && tileKind == Kind::node && !unfaded;
    if (faded && dragging) // dragged over other tiles: fade over the sidebar, not over them
    {
        g.setColour(juce::Colour(theme::current().sidebar));
        g.fillRoundedRectangle(b, theme::radius);
    }
    if (faded) g.beginTransparencyLayer(0.5f);
    // selected: select @25% over the sidebar replaces the surface (content keeps its colours)
    g.setColour(selected ? juce::Colour(theme::current().sidebar).overlaidWith(juce::Colour(theme::select).withAlpha(0.25f)) : juce::Colour(theme::current().surface));
    g.fillRoundedRectangle(b, theme::radius);
    if ((isMouseOver(true) || edit.isOver()) && !dragging) // edit.isOver(): its button state (also settable, for snapshots)
    {
        g.setColour(juce::Colour(theme::current().hover));
        fillEditColumn(g, b.withLeft((float) editX));
    }
    if (tileKind == Kind::node)
    {
        if (dots) dots->drawWithin(g, b.withWidth((float) handleW), juce::RectanglePlacement::stretchToFit, 1.f);
        g.setColour(juce::Colour(isMissing() ? theme::danger : theme::current().ink));
        g.setFont(theme::font(theme::fontLabel, true));
        g.drawText(name, juce::Rectangle<float>(32.f, 4.f, nameW, 15.f), juce::Justification::centredLeft, true);
        theme::drawMeterBar(g, { 32.f, 23.f, 164.f, 8.f }, inLevel, juce::Colour(theme::meterIn));
        theme::drawMeterBar(g, { 32.f, 37.f, 164.f, 8.f }, outLevel, juce::Colour(theme::meterOut));
        theme::drawMeterBar(g, { 32.f, 50.f, 164.f, 8.f }, grLevel, juce::Colour(theme::meterGr));
    }
    else
    {
        const auto line = [](float y) { return juce::Rectangle<float>(8.f, y, (float) editX - 12.f, 15.f); };
        theme::drawKeyValue(g, line(4.f), name + ":", subtitleText);
        if (tileKind == Kind::input)
        {
            theme::drawKeyValue(g, line(23.f), "Listening:", listenText, juce::Colour(listenError.isNotEmpty() ? theme::danger : theme::current().ink));
            theme::drawMeterBar(g, { 8.f, 46.f, 164.f, 8.f }, inLevel, juce::Colour(theme::meterIn));
        }
        else theme::drawMeterBar(g, { 8.f, 23.f, 164.f, 8.f }, outLevel, juce::Colour(theme::meterOut));
    }
    if (faded) g.endTransparencyLayer();
}

void NodeTile::paintUnfaded(juce::Graphics& g)
{
    const juce::ScopedValueSetter<bool> noFade(unfaded, true);
    {
        juce::Graphics::ScopedSaveState save(g);
        paint(g);
    }
    for (auto* c : getChildren())
        if (c->isVisible())
        {
            juce::Graphics::ScopedSaveState save(g);
            g.setOrigin(c->getPosition());
            if (g.reduceClipRegion(c->getLocalBounds())) c->paintEntireComponent(g, true); // true: skip the bypass 50% alpha
        }
    paintOverChildren(g);
}

void NodeTile::paintOverChildren(juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    if (warning.isNotEmpty())
    {
        g.setColour(juce::Colour(theme::danger));
        g.drawRoundedRectangle(b.reduced(0.5f), theme::radius, 1.f);
    }
    // Over the children so the pressed edit column cannot cover it. Bypassed: the stroke's own 50% over the sidebar (opaque,
    // so the faded fill under it does not show through), as if it were inside the tile's 50% layer.
    if (selected)
        theme::drawSelection(g, b, theme::radius, bypassed && tileKind == Kind::node && !unfaded
                                                      ? juce::Colour(theme::current().sidebar).interpolatedWith(juce::Colour(theme::select), 0.5f)
                                                      : juce::Colour(theme::select));
    // Keyboard focus rings are painted here, not by the buttons, so a bypassed tile does not fade them. Ink with a surface
    // line inside stands out on every tile colour in both themes; select yellow hardly does on the light one.
    for (auto* c : { &bypass, &remove, &edit })
        if (c->hasRing())
        {
            const auto r = c == &edit ? c->getBounds().toFloat().reduced(2.f) : c->getBounds().toFloat().expanded(1.f);
            theme::drawSelection(g, r, theme::radius, juce::Colour(theme::current().ink));
            g.setColour(juce::Colour(theme::current().surface));
            g.drawRoundedRectangle(r.reduced(2.5f), theme::radius - 2.f, 1.f);
        }
}

void NodeTile::resized()
{
    edit.setBounds(editX, 0, getWidth() - editX, getHeight());
    moveUp.setBounds(0, 0, handleW / 2, getHeight()); // side by side: read as up, then down
    moveDown.setBounds(handleW / 2, 0, handleW / 2, getHeight());
    remove.setBounds(238, 2, 20, 20);
    bypass.setBounds(238, 22, 20, 20);
}
}
