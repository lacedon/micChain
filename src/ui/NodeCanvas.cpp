#include "ui/NodeCanvas.h"
#include <map>
#include "engine/PlaceholderNode.h"

namespace micchain
{
namespace
{
constexpr int sideX = 16, tileW = 288, tileH = 64, pitch = 80, listTop = 110, slideMs = 120;
juce::Rectangle<int> slotBounds(int i) { return { sideX, i * pitch, tileW, tileH }; }
double easeOut(double startMs) // 0..1 progress of a slide started at startMs (0 = already done)
{
    const double p = juce::jlimit(0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - startMs) / slideMs);
    return 1.0 - (1.0 - p) * (1.0 - p);
}
// Landing index for a dragged tile centred at y: nearest fixed slot (not the tiles' current, possibly sliding, bounds).
// Shared by the live gap and the drop so they always agree.
int landingIndex(int y, int n)
{
    std::vector<juce::Rectangle<int>> b;
    for (int i = 0; i < n; ++i) b.push_back(slotBounds(i));
    return dropIndexForY(y, b);
}
}

int dropIndexForY(int y, const std::vector<juce::Rectangle<int>>& b)
{
    int best = 0, bestD = std::numeric_limits<int>::max();
    for (int i = 0; i < (int) b.size(); ++i)
        if (const int d = std::abs(y - b[(size_t) i].getCentreY()); d < bestD) { bestD = d; best = i; }
    return best;
}

std::vector<PluginMenuGroup> buildPluginMenuModel(const juce::KnownPluginList& l)
{
    std::map<juce::String, std::vector<PluginMenuEntry>> by;
    for (auto& d : l.getTypes())
        if (isUsableEffect(d))
            by[d.manufacturerName.isEmpty() ? "Other" : d.manufacturerName].push_back({ d.name, "plugin:" + d.createIdentifierString() });
    std::vector<PluginMenuGroup> out;
    for (auto& [m, e] : by)
    {
        std::sort(e.begin(), e.end(), [](auto& a, auto& b) { return a.label.compareNatural(b.label) < 0; });
        out.push_back({ m, std::move(e) });
    }
    return out;
}

void AddChainButton::paintButton(juce::Graphics& g, bool over, bool down)
{
    const auto accent = juce::Colour(theme::accent);
    g.setColour(down ? accent.darker(0.1f) : over ? accent.brighter(0.1f) : accent);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), theme::radius);
    g.setColour(juce::Colour(theme::onAccent)); // the button label stays dark in every theme
    g.setFont(theme::font(theme::fontCta, true));
    g.drawText(getButtonText(), getLocalBounds().translated(0, -1), juce::Justification::centred, false); // design: 1 px above centre
}

namespace
{
// Plugin tiles show the plugin's own name; placeholders "Missing: <name from saved description>".
juce::String tileName(const NodeRegistry& r, const juce::String& typeId, NodeBase* n)
{
    if (auto* p = dynamic_cast<PluginNode*>(n); p != nullptr && p->plugin() != nullptr) return p->plugin()->getName();
    if (auto* ph = dynamic_cast<PlaceholderNode*>(n))
    {
        juce::String name = ph->pluginName().isNotEmpty() ? ph->pluginName() : typeId;
        if (auto xml = juce::XmlDocument::parse(ph->getStateTree()["description"].toString())) name = xml->getStringAttribute("name", name);
        return "Missing: " + name;
    }
    return r.displayName(typeId);
}
juce::String listenName(ListenMode m) { return m == ListenMode::Off ? "Off" : m == ListenMode::On ? "On" : "Auto"; }
}

NodeCanvas::NodeCanvas(ChainController& c, const NodeRegistry& r) : controller(c), registry(r)
{
    source = std::make_unique<NodeTile>(ChainController::invalidId, "Input", nullptr, NodeTile::Kind::input);
    sink = std::make_unique<NodeTile>(ChainController::invalidId, "Output", nullptr, NodeTile::Kind::output);
    source->onOpen = [this](ChainController::EntryId) { select(sourceEntryId); };
    sink->onOpen = [this](ChainController::EntryId) { select(sinkEntryId); };
    setSourceName({});
    setSinkName({});
    source->setListening("On");

    processingToggle.setButtonText("Processing is on");
    processingToggle.setToggleState(true, juce::dontSendNotification);
    processingToggle.setTitle("Process microphone (R toggles raw compare)");
    processingToggle.setTooltip("Uncheck to hear the raw microphone (R)");
    processingToggle.onClick = [this]
    {
        const bool on = processingToggle.getToggleState();
        processingToggle.setButtonText(on ? "Processing is on" : "Processing is off (raw mic)");
        if (onProcessingChanged) onProcessingChanged(on);
    };
    presetsBox.addItem("Presets", 1); // a real item: nothing-selected text would be drawn greyed
    presetsBox.setSelectedId(1, juce::dontSendNotification);
    presetsBox.setTitle("Presets");
    addButton.onClick = [this] { select(addChainEntryId); };
    for (auto* c : std::initializer_list<juce::Component*> { &processingToggle, &presetsBox, &addButton }) theme::showKeyboardFocus(*c);
    latencyHelp.setTip(latencyHelpText());

    list.setViewedComponent(&content, false);
    list.setScrollBarsShown(true, false); // vertical only, and only on overflow
    dragShadow.setInterceptsMouseClicks(false, false);
    content.addChildComponent(dragShadow);
    for (auto* x : std::initializer_list<juce::Component*> { source.get(), &processingToggle, &presetsBox, &list, &addButton, sink.get(), &latencyView, &latencyHelp, &cpuView })
        addAndMakeVisible(*x);
    controller.addChangeListener(this);
    rebuild();
    startTimerHz(30);
}

NodeCanvas::~NodeCanvas() { controller.removeChangeListener(this); }

int NodeCanvas::numNodeTiles() const { return (int) tiles.size(); }
NodeTile* NodeCanvas::nodeTile(int i) const { return juce::isPositiveAndBelow(i, (int) tiles.size()) ? tiles[(size_t) i].get() : nullptr; }
NodeTile* NodeCanvas::tileForEntry(ChainController::EntryId id) const
{
    for (auto& t : tiles) if (t->getEntryId() == id) return t.get();
    return nullptr;
}
NodeTile* NodeCanvas::sourceTile() const { return source.get(); }
NodeTile* NodeCanvas::sinkTile() const { return sink.get(); }

void NodeCanvas::dropTile(ChainController::EntryId id, int y)
{
    dragShadow.setVisible(false);
    const int to = landingIndex(y, (int) tiles.size());
    std::map<NodeTile*, int> was; // on-screen y before the drop; tile instances survive the rebuild
    for (auto& t : tiles) was[t.get()] = t->getY();
    dragFrom = dragTarget = -1;
    if (to != controller.indexOf(id)) controller.move(id, to); // broadcasts synchronously -> rebuild -> layoutTiles
    else layoutTiles();
    // The final layout equals the gap layout, so only the dropped tile (and slides still running) move: continue from where they were.
    for (auto& t : tiles)
        if (const int y = t->getY(); was.count(t.get()) && was[t.get()] != y) { t->setTopLeftPosition(sideX, was[t.get()]); slideTo(*t, y); }
}

juce::Rectangle<int> NodeCanvas::dragGapBounds() const { return dragTarget >= 0 ? slotBounds(dragTarget) : juce::Rectangle<int>(); }

juce::Rectangle<int> NodeCanvas::dragGhostBounds() const
{
    const auto* t = nodeTile(dragFrom);
    if (dragTarget < 0 || t == nullptr || !t->isDragging()) return {};
    const auto gap = dragGapBounds();
    return gap.withY(juce::roundToInt(ghostSlide.fromY + (gap.getY() - ghostSlide.fromY) * easeOut(ghostSlide.startMs)));
}

int NodeCanvas::visualSlot(int i) const
{
    if (dragFrom < 0) return i;
    if (i == dragFrom) return dragTarget;
    if (dragFrom < i && i <= dragTarget) return i - 1; // dragging down: the tiles it passed move up
    if (dragTarget <= i && i < dragFrom) return i + 1; // dragging up: they move down
    return i;
}

void NodeCanvas::dragMoved(NodeTile& tile, int centreY)
{
    if (dragFrom < 0 || nodeTile(dragFrom) != &tile)
    {
        for (int i = 0; i < (int) tiles.size(); ++i) if (tiles[(size_t) i].get() == &tile) dragFrom = i;
        dragTarget = -1;
        slides.erase(&tile); // re-grabbed mid drop slide: the pointer owns it now
    }
    const int to = landingIndex(centreY, (int) tiles.size());
    if (to == dragTarget) return; // gap unchanged: leave running slides alone
    const auto ghost = dragGhostBounds();
    // first gap of a drag: appear in place; later: slide from where the ghost is now
    ghostSlide = { ghost.isEmpty() ? slotBounds(to).getY() : ghost.getY(), 0,
                   ghost.isEmpty() || !animated ? 0.0 : juce::Time::getMillisecondCounterHiRes() };
    if (ghostSlide.startMs > 0 && !slideTimer.isTimerRunning()) slideTimer.startTimerHz(60);
    dragTarget = to;
    for (int i = 0; i < (int) tiles.size(); ++i)
        if (i != dragFrom) slideTo(*tiles[(size_t) i], slotBounds(visualSlot(i)).getY());
    content.repaint();
}

void NodeCanvas::slideTo(NodeTile& t, int y)
{
    auto it = slides.find(&t);
    if (!animated || (it == slides.end() && t.getY() == y))
    {
        if (it != slides.end()) slides.erase(it);
        t.setTopLeftPosition(sideX, y);
        return;
    }
    if (it != slides.end() && it->second.toY == y) return;
    slides[&t] = { t.getY(), y, juce::Time::getMillisecondCounterHiRes() };
    if (!slideTimer.isTimerRunning()) slideTimer.startTimerHz(60);
}

void NodeCanvas::tickSlides()
{
    for (auto it = slides.begin(); it != slides.end();)
    {
        if (it->first->isDragging()) { it = slides.erase(it); continue; }
        const double e = easeOut(it->second.startMs);
        it->first->setTopLeftPosition(sideX, juce::roundToInt(it->second.fromY + (it->second.toY - it->second.fromY) * e));
        it = e >= 1.0 ? slides.erase(it) : std::next(it);
    }
    if (slides.empty() && easeOut(ghostSlide.startMs) >= 1.0) slideTimer.stopTimer();
    content.repaint(); // tile shadows and the ghost follow
}

void NodeCanvas::setSourceName(const juce::String& n) { source->setSubtitle(n.isEmpty() ? "No microphone" : n); }
void NodeCanvas::setSinkName(const juce::String& n) { sink->setSubtitle(n.isEmpty() ? "No output" : n); }

void NodeCanvas::setModel(const HeaderBar::Model& m)
{
    juce::String mic, out;
    for (auto& d : m.devices) { if (d.uid == m.micUid) mic = d.name; if (d.uid == m.sinkUid) out = d.name; }
    setSourceName(mic);
    setSinkName(out);
    if (m.muted) sink->setSubtitle("Muted - " + sink->subtitle());
    const bool error = m.status.startsWith("Error:");
    source->setListening(error ? "Error" : listenName(m.listenMode), error ? m.status : juce::String(), m.status); // tooltip: mic + full status
    processingToggle.setToggleState(!m.rawCompare, juce::dontSendNotification);
    processingToggle.setButtonText(m.rawCompare ? "Processing is off (raw mic)" : "Processing is on");
    const auto l = formatLatency(m.latency);
    latencyView.set(l.text, l.overBudget ? std::optional<juce::Colour>(juce::Colour(theme::danger)) : std::nullopt);
    latencyView.setTooltip(latencyBreakdown(m.latency));
    cpuView.set(formatCpu(m.cpu));
    layoutFooter();
}

juce::String NodeCanvas::latencyHelpText()
{
    return "Delay from your mic to MicChain's output.\n"
           "Under 10 ms: feels instant. Aim for this live.\n"
           "10-20 ms: noticeable when you monitor yourself.\n"
           "Over 20-30 ms: distracting, lip-sync drifts.";
}

void NodeCanvas::layoutFooter()
{
    const int y = getHeight() - 24, w = (int) std::ceil(theme::keyValueWidth("Latency:", latencyView.text())) + 1;
    latencyView.setBounds(sideX, y, juce::jmin(w, tileW / 2), 15);
    latencyHelp.setBounds(latencyView.getRight() + 3, latencyView.getBounds().getCentreY() - theme::HelpIcon::size / 2,
                          theme::HelpIcon::size, theme::HelpIcon::size);
}

bool NodeCanvas::moveBy(ChainController::EntryId id, int delta, bool focus)
{
    auto* tile = tileForEntry(id);
    // moving: controller.move() runs plugin code, which may run a message loop that delivers a key repeat
    const int from = controller.indexOf(id), to = from + delta; // -1: removed, the tile not rebuilt yet
    if (tile == nullptr || moving || from < 0) return false;
    if (!juce::isPositiveAndBelow(to, controller.size()))
    {
        announce(tile->getDisplayName() + (delta < 0 ? " is already first" : " is already last"));
        return false;
    }
    const juce::ScopedValueSetter<bool> guard(moving, true);
    // Not after the move: a dialog or the user may take the focus while the plugins are re-created. The tile keeps it, a setting would not.
    if (focus && !tile->hasKeyboardFocus(true)) focusTile(*tile);
    if (!controller.move(id, to)) return false; // broadcasts synchronously -> rebuild; the tile instance (and its focus) survives
    auto* moved = tileForEntry(id);
    if (moved == nullptr) return false; // removed while the plugins were re-created
    scrollTileIntoView(*moved);
    announce(moved->getDisplayName() + " moved to position " + juce::String(controller.indexOf(id) + 1) + " of " + juce::String(controller.size()));
    return true;
}

bool NodeCanvas::handleShortcut(const juce::KeyPress& k)
{
    const bool up = k == juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier, 0);
    if (up || k == juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier, 0))
    {
        auto* target = tileForEntry(selected);
        for (auto& t : tiles)
        {
            if (t->isDragging()) return true; // the drop decides where it goes
            if (t->hasKeyboardRing()) target = t.get(); // not one a mouse click left focused
        }
        if (target == nullptr) return false;
        moveBy(target->getEntryId(), up ? -1 : 1, true);
        return true;
    }
    if (k.getModifiers().isAnyModifierKeyDown() || k.getTextCharacter() != 'r') return false;
    processingToggle.setToggleState(!processingToggle.getToggleState(), juce::dontSendNotification);
    processingToggle.onClick(); // sync, unlike triggerClick()
    return true;
}

void NodeCanvas::setPresetsEnabled(bool e)
{
    presetsBox.setEnabled(e);
    presetsBox.setAlpha(e ? 1.f : theme::disabledAlpha);
}

void NodeCanvas::setSelectedEntry(ChainController::EntryId id)
{
    applySelection(id);
    if (auto* t = tileForEntry(selected)) scrollTileIntoView(*t);
}

void NodeCanvas::applySelection(ChainController::EntryId id)
{
    const bool fixed = id == sourceEntryId || id == sinkEntryId || id == addChainEntryId;
    selected = fixed || tileForEntry(id) != nullptr ? id : ChainController::invalidId;
    source->setSelected(selected == sourceEntryId);
    sink->setSelected(selected == sinkEntryId);
    for (auto& t : tiles) t->setSelected(t->getEntryId() == selected);
}

void NodeCanvas::select(ChainController::EntryId id)
{
    setSelectedEntry(id);
    if (onOpen) onOpen(selected);
}

void NodeCanvas::scrollTileIntoView(const NodeTile& t)
{
    const auto area = list.getViewArea();
    if (t.getY() < area.getY()) list.setViewPosition(0, t.getY());
    else if (t.getBottom() > area.getBottom()) list.setViewPosition(0, t.getBottom() + 8 - area.getHeight());
}

void NodeCanvas::changeListenerCallback(juce::ChangeBroadcaster*) { rebuild(); }

void NodeCanvas::timerCallback()
{
    for (auto& t : tiles) t->updateMeters();
    if (const auto g = dragGhostBounds(); !g.isEmpty()) content.repaint(g); // the ghost's meters stay live
    source->setLevel(inMeter != nullptr ? meterLevelToProportion(inMeter->peak) : 0.f);
    sink->setLevel(outMeter != nullptr ? meterLevelToProportion(outMeter->peak) : 0.f);
}

// A member, not the tile's lambda: the removal destroys the tile and the lambda with it.
void NodeCanvas::removeNode(ChainController::EntryId id)
{
    const auto* tile = tileForEntry(id);
    const bool fromKeyboard = tile != nullptr && tile->hasKeyboardRing();
    const int index = controller.indexOf(id);
    // plugin code run by the removal may edit the chain too, so look at the tiles only afterwards
    if (!controller.remove(id) || !fromKeyboard) return;
    if (auto* peer = getPeer(); peer != nullptr && !peer->isFocused()) return; // a dialog or another app has the focus
    // JUCE hands the focus on within the list, without a ring. Anywhere else the user moved it while the plugins were re-created.
    if (auto* now = theme::windowFocus(*this); now != nullptr && now != &list && !list.isParentOf(now)) return;
    for (auto& t : tiles) if (t->hasKeyboardRing()) return;
    if (tiles.empty()) addButton.grabKeyboardFocus();
    else focusTile(*tiles[(size_t) juce::jlimit(0, (int) tiles.size() - 1, index)]);
}

void NodeCanvas::rebuild()
{
    std::vector<std::unique_ptr<NodeTile>> next;
    ChainController::EntryId added = ChainController::invalidId;
    bool anyKept = false;
    for (int i = 0; i < controller.size(); ++i)
    {
        const auto id = controller.entryId(i);
        std::unique_ptr<NodeTile> t;
        for (auto& o : tiles) if (o && o->getEntryId() == id) t = std::move(o);
        if (t == nullptr)
        {
            t = std::make_unique<NodeTile>(id, tileName(registry, controller.typeId(i), controller.liveNode(id)), controller.liveNode(id));
            t->onOpen = [this](ChainController::EntryId e) { select(e); };
            t->onBypassChanged = [this](ChainController::EntryId e, bool b) { controller.setBypassed(e, b); };
            t->onRemove = [this](ChainController::EntryId e) { removeNode(e); };
            t->onMove = [this](ChainController::EntryId e, int delta) { moveBy(e, delta); };
            t->onDropped = [this](NodeTile& tile, int y) { dropTile(tile.getEntryId(), y); };
            t->onDragMoved = [this](NodeTile& tile, int y)
            {
                dragMoved(tile, y);
                dragShadow.setBounds(tile.getBounds().expanded(12));
                dragShadow.setVisible(true);
                dragShadow.toFront(false);
                tile.toFront(false);
                const auto p = list.getLocalPoint(nullptr, juce::Desktop::getMousePosition());
                list.autoScroll(p.x, p.y, 40, 12); // edge auto-scroll while dragging; fires per mouse move
                content.repaint();
            };
            content.addAndMakeVisible(*t);
            added = id;
        }
        else anyKept = true;
        t->setDisplayName(tileName(registry, controller.typeId(i), controller.liveNode(id))); // the plugin may load or fail now
        t->setNode(controller.liveNode(id)); // after the name: the tooltip may show it
        t->updateMeters();
        next.push_back(std::move(t));
    }
    slides.clear(); // before the old tiles go
    tiles = std::move(next); // unmatched old tiles are destroyed here
    dragFrom = dragTarget = -1; // a model change mid-drag closes the gap; the next drag move reopens it at the new indices
    dragShadow.setVisible(false);
    layoutTiles();
    const auto before = selected;
    applySelection(selected); // re-apply by id; clears if removed. No scroll: a reorder/remove keeps the view where it is
    if (!anyKept) list.setViewPosition(0, 0); // whole-chain load (preset, restore, default): fresh ids, start at the top
    else if (auto* t = tileForEntry(added)) scrollTileIntoView(*t);
    if (before != selected && onOpen) onOpen(selected); // the selected node is gone: back to Home
    if (onRebuilt) onRebuilt();
    repaint();
}

void NodeCanvas::layoutTiles()
{
    const int n = (int) tiles.size();
    content.setSize(juce::jmax(1, list.getWidth() - list.getScrollBarThickness()),
                    juce::jmax(list.getHeight(), n > 0 ? n * pitch - (pitch - tileH) + 8 : 0)); // + room for the last shadow
    slides.clear();
    slideTimer.stopTimer();
    for (int i = 0; i < n; ++i)
        if (!tiles[(size_t) i]->isDragging()) tiles[(size_t) i]->setBounds(slotBounds(visualSlot(i)));
    content.repaint();
}

void NodeCanvas::ListContent::paint(juce::Graphics& g)
{
    if (owner.tiles.empty())
    {
        g.setColour(juce::Colour(theme::current().ink).withAlpha(0.5f));
        g.setFont(theme::font(theme::fontBody));
        g.drawText("No processing nodes. Use + Add Chain to add one.", owner.list.getViewArea(), juce::Justification::centred, true);
        return;
    }
    for (auto& t : owner.tiles)
    {
        if (t->isDragging()) continue; // DragShadow draws that one
        auto s = theme::tileShadow();
        if (t->isBypassed()) s.colour = s.colour.withMultipliedAlpha(0.5f);
        // keep the shadow out from under the tile: a bypassed (50%) tile would show it through
        const auto r = t->getBounds().toFloat();
        juce::Path outside;
        outside.addRectangle(r.expanded(16.f));
        outside.addRoundedRectangle(r, theme::radius);
        outside.setUsingNonZeroWinding(false);
        juce::Graphics::ScopedSaveState save(g);
        g.reduceClipRegion(outside);
        theme::drawShadow(g, r, s);
    }
    // Landing ghost: the dragged tile painted live (its current look minus the bypass fade, so a bypassed tile's ghost is
    // not doubly faded: selection stroke, meters; no hover or shadow while dragging) at ghostAlpha, over the shadows and
    // under the tiles.
    if (const auto gb = owner.dragGhostBounds(); !gb.isEmpty())
    {
        juce::Graphics::ScopedSaveState save(g);
        g.setOrigin(gb.getPosition());
        g.reduceClipRegion(gb.withZeroOrigin());
        g.beginTransparencyLayer(ghostAlpha);
        owner.nodeTile(owner.dragFrom)->paintUnfaded(g);
        g.endTransparencyLayer();
    }
}

void NodeCanvas::DragShadow::paint(juce::Graphics& g) { theme::drawShadow(g, getLocalBounds().reduced(12).toFloat(), theme::dragShadow()); }

void NodeCanvas::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(theme::current().sidebar));
    if (!addButton.isDown()) theme::drawShadow(g, addButton.getBounds().toFloat(), theme::ctaShadow());
}

void NodeCanvas::resized()
{
    const int h = getHeight();
    source->setBounds(sideX, 8, tileW, tileH);
    processingToggle.setBounds(sideX, 80, 170, 18);
    presetsBox.setBounds(sideX + tileW - 108, 80, 108, 18);
    addButton.setBounds(sideX, h - 160, tileW, 46);
    sink->setBounds(sideX, h - 96, tileW, tileH);
    layoutFooter();
    cpuView.setBounds(sideX + tileW / 2, h - 24, tileW / 2, 15);
    list.setBounds(0, listTop, getWidth(), juce::jmax(0, addButton.getY() - 16 - listTop));
    layoutTiles();
}
}
