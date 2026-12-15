#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include "platform/mac/AggregateDevice.h"

namespace micchain
{
struct DeviceSnapshot { std::vector<mac::DeviceInfo> devices; juce::String defaultInputUid; };
struct Wanted { juce::String preferredInputUid; };                           // saved preference; empty = none
struct Active { juce::String inputUid, blackHoleUid; bool aggregateAlive = false; }; // empty uids = nothing running

struct Action
{
    enum class Kind { None, Rebuild, Stop } kind = Kind::None;
    juce::String inputUid, blackHoleUid; // Rebuild
    juce::String errorText;              // Stop
};

// BlackHole = first device whose name contains "BlackHole". Usable input = not BlackHole, numInputChannels > 0.
Action decideDevices(const DeviceSnapshot& now, const Wanted& wanted, const Active& active);
}
