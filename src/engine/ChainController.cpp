#include "engine/ChainController.h"
#include <algorithm>

namespace micchain
{
ChainController::ChainController(Engine& e, const NodeRegistry& r) : engine(e), registry(r) {}

void ChainController::rebuild(std::vector<Entry> wanted)
{
    std::vector<std::unique_ptr<NodeBase>> nodes;
    for (auto& e : wanted)
    {
        auto n = registry.create(e.typeId);
        jassert(n != nullptr);
        if (e.live != nullptr)
        {
            juce::MemoryBlock state;
            e.live->getStateInformation(state);
            n->setStateInformation(state.getData(), (int) state.getSize());
            n->setBypassed(e.live->isBypassed());
        }
        e.live = n.get();
        nodes.push_back(std::move(n));
    }
    entries = std::move(wanted);
    engine.publishChain(std::make_unique<Chain>(std::move(nodes)));
    sendSynchronousChangeMessage();
}

ChainController::EntryId ChainController::insert(int index, const juce::String& type)
{
    if (registry.create(type) == nullptr) return invalidId;
    auto wanted = entries;
    const auto id = nextId++;
    wanted.insert(wanted.begin() + juce::jlimit(0, size(), index), Entry { id, type, nullptr });
    rebuild(std::move(wanted));
    return id;
}

bool ChainController::remove(EntryId id)
{
    const auto i = indexOf(id);
    if (i < 0) return false;
    auto wanted = entries;
    wanted.erase(wanted.begin() + i);
    rebuild(std::move(wanted));
    return true;
}

bool ChainController::move(EntryId id, int newIndex)
{
    const auto i = indexOf(id);
    if (i < 0) return false;
    auto wanted = entries;
    auto e = wanted[(size_t) i];
    wanted.erase(wanted.begin() + i);
    wanted.insert(wanted.begin() + juce::jlimit(0, size() - 1, newIndex), e);
    rebuild(std::move(wanted));
    return true;
}

bool ChainController::setBypassed(EntryId id, bool b)
{
    auto* n = liveNode(id);
    if (n == nullptr) return false;
    n->setBypassed(b);
    return true;
}

void ChainController::loadDefault()
{
    std::vector<Entry> wanted;
    for (auto id : { "gain", "gate", "eq", "compressor", "limiter" })
        wanted.push_back({ nextId++, id, nullptr });
    rebuild(std::move(wanted));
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
}
