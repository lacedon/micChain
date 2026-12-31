#include "engine/ChainController.h"
#include <algorithm>

namespace micchain
{
ChainController::ChainController(Engine& e, const NodeRegistry& r) : engine(e), registry(r) {}

void ChainController::rebuild(const Engine::GarbageHold&, std::vector<Entry> wanted)
{
    const juce::ScopedValueSetter<bool> now(changing, true);
    std::vector<std::unique_ptr<NodeBase>> nodes;
    std::vector<Entry> kept;
    for (auto& e : wanted)
    {
        // shortcut: plugins are re-created (state copied) on every structural rebuild; keep instances alive across rebuilds if it gets slow/glitchy.
        auto n = registry.create(e.typeId);
        jassert(n != nullptr);
        if (n == nullptr) continue;
        if (e.live != nullptr)
        {
            n->setStateTree(e.live->getStateTree());
            n->setBypassed(e.live->isBypassed());
        }
        e.live = n.get();
        nodes.push_back(std::move(n));
        kept.push_back(e);
    }
    // Publishing prepares the nodes, which may run a message loop that edits the chain: entries must change after it.
    engine.publishChain(std::make_unique<Chain>(std::move(nodes)));
    entries = std::move(kept);
    if (beforeChange) beforeChange();
    sendSynchronousChangeMessage();
}

ChainController::EntryId ChainController::insert(int index, const juce::String& type)
{
    if (!registry.has(type)) return invalidId;
    const Engine::GarbageHold hold(engine);
    auto wanted = entries;
    const auto id = nextId++;
    wanted.insert(wanted.begin() + juce::jlimit(0, size(), index), Entry { id, type, nullptr });
    rebuild(hold, std::move(wanted));
    return id;
}

bool ChainController::remove(EntryId id)
{
    const Engine::GarbageHold hold(engine);
    const auto i = indexOf(id);
    if (i < 0) return false;
    auto wanted = entries;
    wanted.erase(wanted.begin() + i);
    rebuild(hold, std::move(wanted));
    return true;
}

bool ChainController::move(EntryId id, int newIndex)
{
    const Engine::GarbageHold hold(engine);
    const auto i = indexOf(id);
    if (i < 0) return false;
    auto wanted = entries;
    auto e = wanted[(size_t) i];
    wanted.erase(wanted.begin() + i);
    wanted.insert(wanted.begin() + juce::jlimit(0, size() - 1, newIndex), e);
    rebuild(hold, std::move(wanted));
    return true;
}

bool ChainController::setBypassed(EntryId id, bool b)
{
    const Engine::GarbageHold hold(engine); // enabling a plugin restarts it, which may run a message loop that edits the chain
    auto* n = liveNode(id);
    if (n == nullptr) return false;
    n->setBypassed(b);
    return true;
}

void ChainController::loadDefault()
{
    const Engine::GarbageHold hold(engine);
    std::vector<Entry> wanted;
    for (auto id : { "gain", "gate", "eq", "compressor", "limiter" })
        wanted.push_back({ nextId++, id, nullptr });
    rebuild(hold, std::move(wanted));
}

void ChainController::reload()
{
    const Engine::GarbageHold hold(engine);
    rebuild(hold, entries);
}

int ChainController::loadEntries(const std::vector<EntrySpec>& specs)
{
    const juce::ScopedValueSetter<bool> now(changing, true); // before the hold: its garbage collection closes old plugins
    const Engine::GarbageHold hold(engine); // listeners may run a message loop (plugin editors do), and with it collectGarbage()
    std::vector<Entry> wanted;
    std::vector<std::unique_ptr<NodeBase>> nodes;
    for (auto& s : specs)
    {
        auto n = registry.create(s.typeId);
        if (n == nullptr) continue;
        if (s.state.isValid()) n->setStateTree(s.state);
        n->setBypassed(s.bypassed);
        wanted.push_back({ nextId++, s.typeId, n.get() });
        nodes.push_back(std::move(n));
    }
    // Publishing prepares the nodes, which may run a message loop that edits the chain: entries must change after it.
    engine.publishChain(std::make_unique<Chain>(std::move(nodes)));
    entries = std::move(wanted);
    if (beforeChange) beforeChange();
    sendSynchronousChangeMessage();
    return size();
}

int ChainController::size() const { return (int) entries.size(); }
ChainController::EntryId ChainController::entryId(int i) const { return i >= 0 && i < size() ? entries[(size_t) i].id : invalidId; }
juce::String ChainController::typeId(int i) const { return i >= 0 && i < size() ? entries[(size_t) i].typeId : juce::String(); }
int ChainController::indexOf(EntryId id) const
{
    auto it = std::find_if(entries.begin(), entries.end(), [id](const Entry& e) { return e.id == id; });
    return it == entries.end() ? -1 : (int) (it - entries.begin());
}
NodeBase* ChainController::liveNode(EntryId id) const
{
    const auto i = indexOf(id);
    return i < 0 ? nullptr : entries[(size_t) i].live;
}
int ChainController::totalLatencySamples() const
{
    int n = 0;
    for (auto& e : entries) if (!e.live->isBypassed()) n += e.live->getLatencySamples();
    return n;
}
}
