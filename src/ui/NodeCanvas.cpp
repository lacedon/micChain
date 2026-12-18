#include "ui/NodeCanvas.h"
#include <map>
#include "engine/PlaceholderNode.h"

namespace micchain
{
namespace { constexpr int tileW = 120, plusW = 28, gap = 4, margin = 8; }

int dropIndexForX(int x, const std::vector<juce::Rectangle<int>>& b)
{
    int best = 0, bestD = std::numeric_limits<int>::max();
    for (int i = 0; i < (int) b.size(); ++i)
        if (const int d = std::abs(x - b[(size_t) i].getCentreX()); d < bestD) { bestD = d; best = i; }
    return best;
}

std::vector<PluginMenuGroup> buildPluginMenuModel(const juce::KnownPluginList& l)
{
    std::map<juce::String, std::vector<PluginMenuEntry>> by;
    for (auto& d : l.getTypes())
        if (isUsableEffect(d))
            by[d.manufacturerName.isEmpty() ? "Unknown" : d.manufacturerName].push_back({ d.name, "plugin:" + d.createIdentifierString() });
    std::vector<PluginMenuGroup> out;
    for (auto& [m, e] : by)
    {
        std::sort(e.begin(), e.end(), [](auto& a, auto& b) { return a.label.compareNatural(b.label) < 0; });
        out.push_back({ m, std::move(e) });
    }
    return out;
}

namespace
{
// Plugin tiles show the plugin's own name; placeholders "Missing: <name from saved description>".
juce::String tileName(const NodeRegistry& r, const juce::String& typeId, NodeBase* n)
{
    if (auto* p = dynamic_cast<PluginNode*>(n); p != nullptr && p->plugin() != nullptr) return p->plugin()->getName();
    if (auto* ph = dynamic_cast<PlaceholderNode*>(n))
    {
        juce::String name = typeId;
        if (auto xml = juce::XmlDocument::parse(ph->getStateTree()["description"].toString())) name = xml->getStringAttribute("name", name);
        return "Missing: " + name;
    }
    return r.displayName(typeId);
}
}

NodeCanvas::NodeCanvas(ChainController& c, const NodeRegistry& r) : controller(c), registry(r)
{
    source = std::make_unique<NodeTile>(ChainController::invalidId, "Mic", nullptr);
    sink = std::make_unique<NodeTile>(ChainController::invalidId, "Output", nullptr);
    source->onOpen = [this](ChainController::EntryId) { setSelectedEntry(sourceEntryId); if (onOpen) onOpen(sourceEntryId); };
    sink->onOpen = [this](ChainController::EntryId) { setSelectedEntry(sinkEntryId); if (onOpen) onOpen(sinkEntryId); };
    setSourceName({});
    setSinkName({});
    addAndMakeVisible(*source);
    addAndMakeVisible(*sink);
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
int NodeCanvas::numPlusButtons() const { return (int) plus.size(); }
juce::Button* NodeCanvas::plusButton(int slot) const { return juce::isPositiveAndBelow(slot, (int) plus.size()) ? plus[(size_t) slot].get() : nullptr; }

juce::PopupMenu NodeCanvas::buildAddMenu() const
{
    juce::PopupMenu m;
    int i = 1;
    for (auto& id : registry.ids()) m.addItem(i++, registry.displayName(id));
    if (known != nullptr)
    {
        juce::PopupMenu plugins;
        int k = pluginMenuBase;
        for (auto& g : buildPluginMenuModel(*known))
        {
            juce::PopupMenu sub;
            for (auto& e : g.entries) sub.addItem(k++, e.label);
            plugins.addSubMenu(g.manufacturer, sub);
        }
        if (k > pluginMenuBase) m.addSubMenu("Plugins", plugins);
    }
    return m;
}

void NodeCanvas::insertFromMenu(int slot, int result)
{
    if (result >= pluginMenuBase)
    {
        int k = pluginMenuBase;
        if (known != nullptr)
            for (auto& g : buildPluginMenuModel(*known))
                for (auto& e : g.entries) if (k++ == result) { controller.insert(slot, e.typeId); return; }
        return;
    }
    const auto ids = registry.ids();
    if (result >= 1 && result <= (int) ids.size()) controller.insert(slot, ids[(size_t) result - 1]);
}

void NodeCanvas::dropTile(ChainController::EntryId id, int x)
{
    resized(); // snap tiles to their slots: the dragged tile's own bounds sit at x and would always be "closest"
    std::vector<juce::Rectangle<int>> b;
    for (auto& t : tiles) b.push_back(t->getBounds());
    const int to = dropIndexForX(x, b);
    if (to != controller.indexOf(id)) controller.move(id, to); // broadcasts -> rebuild
}

void NodeCanvas::setSourceName(const juce::String& n) { source->setSubtitle(n.isEmpty() ? "No microphone" : n); }

void NodeCanvas::setSinkName(const juce::String& n) { sink->setSubtitle(n.isEmpty() ? "No output" : n); }

void NodeCanvas::setSelectedEntry(ChainController::EntryId id)
{
    selected = id == sourceEntryId || id == sinkEntryId || tileForEntry(id) != nullptr ? id : ChainController::invalidId;
    source->setSelected(selected == sourceEntryId);
    sink->setSelected(selected == sinkEntryId);
    for (auto& t : tiles) t->setSelected(t->getEntryId() == selected);
    if (selected != ChainController::invalidId && selected != sourceEntryId && selected != sinkEntryId) scrollTileIntoView(*tileForEntry(selected));
}

int NodeCanvas::contentWidth() const
{
    const int items = 2 * ((int) tiles.size() + 1) + 1; // source, sink, tiles, and size()+1 plus buttons
    return 2 * margin + (int) tiles.size() * tileW + 2 * tileW + ((int) tiles.size() + 1) * plusW + (items - 1) * gap;
}

void NodeCanvas::fitToViewport()
{
    if (auto* vp = findParentComponentOfClass<juce::Viewport>())
        setSize(juce::jmax(contentWidth(), vp->getWidth()), juce::jmax(1, vp->getHeight() - vp->getScrollBarThickness()));
}

void NodeCanvas::scrollTileIntoView(const NodeTile& t)
{
    if (auto* vp = findParentComponentOfClass<juce::Viewport>())
    {
        const auto area = vp->getViewArea();
        if (t.getX() < area.getX()) vp->setViewPosition(t.getX() - margin, 0);
        else if (t.getRight() > area.getRight()) vp->setViewPosition(t.getRight() + margin - area.getWidth(), 0);
    }
}

void NodeCanvas::changeListenerCallback(juce::ChangeBroadcaster*) { rebuild(); }
void NodeCanvas::timerCallback() { for (auto& t : tiles) t->updateMeters(); }

void NodeCanvas::rebuild()
{
    std::vector<std::unique_ptr<NodeTile>> next;
    ChainController::EntryId added = ChainController::invalidId;
    for (int i = 0; i < controller.size(); ++i)
    {
        const auto id = controller.entryId(i);
        std::unique_ptr<NodeTile> t;
        for (auto& o : tiles) if (o && o->getEntryId() == id) t = std::move(o);
        if (t == nullptr)
        {
            t = std::make_unique<NodeTile>(id, tileName(registry, controller.typeId(i), controller.liveNode(id)), controller.liveNode(id));
            t->onOpen = [this](ChainController::EntryId e) { setSelectedEntry(e); if (onOpen) onOpen(e); };
            t->onBypassChanged = [this](ChainController::EntryId e, bool b) { controller.setBypassed(e, b); };
            t->onRemove = [this](ChainController::EntryId e) { controller.remove(e); };
            t->onDropped = [this](NodeTile& tile, int x) { dropTile(tile.getEntryId(), x); };
            t->onDragMoved = [this](NodeTile&, int)
            {
                if (auto* vp = findParentComponentOfClass<juce::Viewport>())
                {
                    const auto p = vp->getLocalPoint(nullptr, juce::Desktop::getMousePosition());
                    vp->autoScroll(p.x, p.y, 40, 12); // edge auto-scroll while dragging; fires per mouse move
                }
            };
            addAndMakeVisible(*t);
            added = id;
        }
        t->setNode(controller.liveNode(id));
        t->updateMeters();
        next.push_back(std::move(t));
    }
    tiles = std::move(next); // unmatched old tiles are destroyed here

    while ((int) plus.size() < controller.size() + 1)
    {
        auto b = std::make_unique<juce::TextButton>("+");
        b->setTitle("Add node");
        b->setTooltip("Add node here");
        auto* raw = b.get();
        b->onClick = [this, raw]
        {
            int slot = 0;
            for (int i = 0; i < (int) plus.size(); ++i) if (plus[(size_t) i].get() == raw) slot = i;
            buildAddMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(raw),
                [safe = juce::Component::SafePointer<NodeCanvas>(this), slot](int r) { if (safe) safe->insertFromMenu(slot, r); });
        };
        addAndMakeVisible(*b);
        plus.push_back(std::move(b));
    }
    plus.resize((size_t) controller.size() + 1);
    fitToViewport();
    resized(); // fitToViewport only lays out when the size changed
    setSelectedEntry(selected); // re-apply by id; clears if removed
    if (auto* t = tileForEntry(added)) scrollTileIntoView(*t);
    repaint();
}

void NodeCanvas::resized()
{
    auto r = getLocalBounds().reduced(margin);
    int x = r.getX();
    auto place = [&](juce::Component& c, int w) { c.setBounds(x, r.getY(), w, r.getHeight()); x += w + gap; };
    place(*source, tileW);
    for (size_t i = 0; i < tiles.size(); ++i) { place(*plus[i], plusW); place(*tiles[i], tileW); }
    place(*plus.back(), plusW);
    place(*sink, tileW);
}
}
