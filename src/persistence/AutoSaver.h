#pragma once
#include <optional>
#include <juce_events/juce_events.h>
#include "engine/ChainController.h"
#include "engine/DeviceDecision.h"
#include "persistence/PresetStore.h"

namespace micchain
{
// Baseline = state at construction (no save if nothing changes). Debounced autosave. Each tick serializes the chain; if the XML differs from the last saved/seen XML and has been
// unchanged for debounceMs, or maxWaitMs have passed since the first unsaved change, writes PresetStore::saveCurrent. Preserves "inputDeviceUid" via setInputDeviceUid.
class AutoSaver : private juce::Timer
{
public:
    AutoSaver(ChainController&, PresetStore&, int debounceMs = 1000);
    ~AutoSaver() override;
    void setMonitorDeviceUid(const juce::String&); // saved as root "monitorDeviceUid" (empty = omitted)
    void setMonitorGainDb(float);                  // saved as root "monitorGainDb" once set
    void setBufferSize(int);                       // saved as root "bufferSize" once set
    void setProcessingEnabled(bool);               // saved as root "processingEnabled" once set
    void setListenMode(ListenMode);                // saved as root "listenMode" ("off"|"on"|"auto") once set
    void setSinkDeviceUid(const juce::String&);    // saved as root "sinkDeviceUid" (always; empty = BlackHole default)
    void setSinkChannel(int);                      // saved as root "sinkChannel" (0-based first channel of the pair)
    void setInputDeviceUid(const juce::String&); // included in the saved root; a change counts as a change
    void rememberInputDeviceUid(const juce::String&); // audio started: keeps this mic only if none is saved or chosen yet
    // Deterministic driver; the real timer calls tick(Time::getMillisecondCounterHiRes()).
    void tick(juce::int64 nowMs);
    juce::String problem() const; // why changes are not being saved; empty while saving works
    void flush(); // save now if the state differs from the last save (call on quit)
private:
    void timerCallback() override;
    ChainController& controller;
    PresetStore& store;
    int debounceMs;
    // A plugin's state may differ on every read and never rest; this then bounds what a crash loses, at one write per wait.
    static constexpr int maxWaitMs = 30000;
    juce::ValueTree tree() const;
    juce::String serialize() const;
    std::optional<float> monDb;
    int bufSize = 0;
    std::optional<bool> procEnabled;
    std::optional<ListenMode> listenMode;
    int sinkCh = 0;
    juce::String sinkUid, monUid, uid, savedXml, seenXml;
    juce::int64 changedAt = 0, firstChangeAt = 0;
    bool changing = false, failed = false;
};

// Launch: shows the saved chain, or the default chain if nothing usable is saved. A current.xml that could not be loaded completely
// is copied to current.bad-*.xml before anything may replace it (see PresetStore::backupCurrent).
// Returns what to tell the user; empty if nothing was left out, on a first launch, or if AutoSaver::problem() already tells it.
juce::String restoreCurrent(ChainController&, PresetStore&, const juce::ValueTree& saved);
}
