#pragma once
#include <functional>
#include <vector>
#include <juce_events/juce_events.h>
#include "engine/Engine.h"
#include "engine/NodeRegistry.h"

namespace micchain
{
// Message-thread only. Single owner of the chain structure. Every structural op builds a NEW Chain from the registry,
// copies state + bypass from the live nodes, and publishes it. Broadcasts a (synchronous) change after each structural op.
class ChainController : public juce::ChangeBroadcaster
{
public:
    using EntryId = int;
    static constexpr EntryId invalidId = -1;

    ChainController(Engine&, const NodeRegistry&);

    // index is clamped to [0, size()]. Returns the new entry id, or invalidId (nothing changes, no publish/notify) for an unknown typeId.
    EntryId insert(int index, const juce::String& typeId);
    bool remove(EntryId);                 // false if unknown id (no publish/notify)
    bool move(EntryId, int newIndex);     // newIndex = final position, clamped to [0, size()-1]; false if unknown id
    bool setBypassed(EntryId, bool);      // sets the flag on the live node; no rebuild, no publish, no notify; false if unknown id
    struct EntrySpec { juce::String typeId; bool bypassed = false; juce::ValueTree state; }; // state = NodeBase::getStateTree(); invalid = defaults
    // Replaces the whole chain with ONE rebuild: one publish, one change notification. Unknown typeIds are skipped.
    // Returns the number of entries loaded. Fresh entry ids.
    int loadEntries(const std::vector<EntrySpec>&);
    std::function<void()> beforeChange; // called after the new chain is published, before the change notification (old nodes still alive); lets UI drop editors of old plugin instances
    bool isKnownType(const juce::String& typeId) const { return registry.has(typeId); }
    void loadDefault();                   // gain, gate, eq, compressor, limiter; fresh ids
    void reload();                        // re-creates every node, keeping ids, state and bypass

    // True while the chain is replaced, until all listeners were notified. Plugin code that runs in there may run a message loop.
    bool isChanging() const { return changing; }

    int size() const;
    EntryId entryId(int index) const;     // invalidId if out of range
    juce::String typeId(int index) const;
    int indexOf(EntryId) const;           // -1 if unknown
    // Node in the most recently published chain; valid until the next structural change. nullptr if unknown id.
    NodeBase* liveNode(EntryId) const;
    // Keeps every node that is live now or while the hold exists alive. Take it before reading liveNode() around code that
    // may run a message loop (a plugin creating its editor): the chain may be edited and garbage collected in there.
    [[nodiscard]] Engine::GarbageHold holdGarbage() const { return Engine::GarbageHold(engine); }
    int totalLatencySamples() const;      // sum of the non-bypassed live nodes' getLatencySamples() (as of the last prepare)

private:
    Engine& engine;
    const NodeRegistry& registry;
    struct Entry { EntryId id; juce::String typeId; NodeBase* live; };
    std::vector<Entry> entries;
    // Entries with live == nullptr get fresh nodes; others copy state + bypass. The caller takes the hold BEFORE reading
    // entries: its garbage collection runs node destructors, which may run a message loop that edits the chain.
    void rebuild(const Engine::GarbageHold&, std::vector<Entry> wanted);
    EntryId nextId = 1;
    bool changing = false;
};
}
