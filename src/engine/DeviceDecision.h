#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <vector>
#include "platform/mac/AggregateDevice.h"

namespace micchain
{
// Off/On = always release/hold the mic. Auto = hold it only while another app reads BlackHole (AutoListen).
enum class ListenMode { Off, On, Auto };
inline bool shouldBringUp(ListenMode m) { return m == ListenMode::On; }
// Saved root attribute "listenMode" ("off"|"on"|"auto"); if absent/unknown, legacy "processingEnabled" (bool); missing = On.
inline ListenMode listenModeFromSaved(const juce::ValueTree& t)
{
    const auto m = t.isValid() ? t.getProperty("listenMode").toString() : juce::String();
    if (m == "auto") return ListenMode::Auto;
    if (m == "on") return ListenMode::On;
    if (m == "off") return ListenMode::Off;
    return t.isValid() && !(bool) t.getProperty("processingEnabled", true) ? ListenMode::Off : ListenMode::On;
}

struct DeviceSnapshot { std::vector<mac::DeviceInfo> devices; juce::String defaultInputUid; };
struct Wanted { juce::String preferredInputUid, monitorUid; };                           // saved preference; empty = none
struct Active { juce::String inputUid, sinkUid; bool aggregateAlive = false; juce::String monitorUid; }; // empty uids = nothing running

struct Action
{
    enum class Kind { None, Rebuild, Stop } kind = Kind::None;
    juce::String inputUid, sinkUid, monitorUid; // Rebuild (monitorUid empty = none)
    juce::String errorText;              // Stop
};

// Sink (BlackHole by default) = first device whose name contains "BlackHole". Usable input = not BlackHole, numInputChannels > 0.
Action decideDevices(const DeviceSnapshot& now, const Wanted& wanted, const Active& active);
}
