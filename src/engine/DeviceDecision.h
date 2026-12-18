#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <vector>
#include "platform/mac/AggregateDevice.h"

namespace micchain
{
// Whether MicChain holds the microphone. A third mode (Auto) can be added here later.
enum class ListenMode { Off, On };
inline bool shouldBringUp(ListenMode m) { return m == ListenMode::On; }
// Saved root attribute "processingEnabled" (bool); missing = On.
inline ListenMode listenModeFromSaved(const juce::ValueTree& t) { return t.isValid() && !(bool) t.getProperty("processingEnabled", true) ? ListenMode::Off : ListenMode::On; }

struct DeviceSnapshot { std::vector<mac::DeviceInfo> devices; juce::String defaultInputUid; };
struct Wanted { juce::String preferredInputUid, monitorUid; };                           // saved preference; empty = none
struct Active { juce::String inputUid, blackHoleUid; bool aggregateAlive = false; juce::String monitorUid; }; // empty uids = nothing running

struct Action
{
    enum class Kind { None, Rebuild, Stop } kind = Kind::None;
    juce::String inputUid, blackHoleUid, monitorUid; // Rebuild (monitorUid empty = none)
    juce::String errorText;              // Stop
};

// BlackHole = first device whose name contains "BlackHole". Usable input = not BlackHole, numInputChannels > 0.
Action decideDevices(const DeviceSnapshot& now, const Wanted& wanted, const Active& active);
}
