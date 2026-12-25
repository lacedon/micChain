#pragma once
#include <juce_data_structures/juce_data_structures.h>
#include <vector>
#include "platform/mac/AggregateDevice.h"
#include "platform/mac/MicAccess.h"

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

// A saved device id; empty for one of MicChain's own aggregates, which an earlier version could save.
juce::String savedDeviceUid(const juce::var&);

// What to do about the permission before opening the device: status empty = open it.
struct MicGate { bool ask = false; juce::String status; };
MicGate micGate(mac::MicAccess);

// The permission as last read, and when to read it again or prompt. Holds the rules; the caller makes the system calls.
struct MicWatch
{
    mac::MicAccess access = mac::MicAccess::authorized;
    bool asked = false; // the prompt was requested for this reading
    bool doubt = false; // one poll said access is gone; not acted on yet
    juce::uint32 lastTick = 0;

    void set(mac::MicAccess reading); // a reading taken before opening the device or waiting
    bool ask();                       // true = request the prompt now (once per reading, until askAgain)
    void askAgain() { asked = false; } // the user changed the mode: an unanswered prompt may be requested once more
    // True = read the permission now. Allowed access is not checked while audio runs with a signal.
    bool due(juce::uint32 now, bool running, float inputPeak);
    bool poll(mac::MicAccess reading); // true = access changed; losing it needs two polls, because it stops audio
};

struct DeviceSnapshot { std::vector<mac::DeviceInfo> devices; juce::String defaultInputUid; };
struct Wanted { juce::String preferredInputUid, monitorUid, sinkUid; };                 // saved preference; empty = none (sink empty = BlackHole)
struct Active { juce::String inputUid, sinkUid; bool aggregateAlive = false; juce::String monitorUid; }; // empty uids = nothing running

struct Action
{
    enum class Kind { None, Rebuild, Stop } kind = Kind::None;
    juce::String inputUid, sinkUid, monitorUid; // Rebuild (monitorUid empty = none)
    juce::String errorText;              // Stop
};

// Sink = preferred sink if present, output-capable and not the mic; else first device named "BlackHole"; else Stop("No output device").
// Usable input = numInputChannels > 0 and not the chosen sink. Monitor must differ from mic and sink. The preference is never rewritten.
Action decideDevices(const DeviceSnapshot& now, const Wanted& wanted, const Active& active);

// A failed start creates and destroys an aggregate device, which is itself a device event. This ends that loop.
struct RestartLimit
{
    juce::String key;
    int failures = 0;
    // Another key forgets the failures, so going back to an earlier set of devices is a change too.
    bool allows(const juce::String& k)
    {
        if (k != key) { key = k; failures = 0; }
        return failures < 5;
    }
    void failed(const juce::String& k) { allows(k); ++failures; }
    void reset() { failures = 0; }
};
// What a start depends on: the devices (without MicChain's own aggregates) and whether each has inputs and outputs, the default
// input and the wanted devices. Not the channel counts: opening a headset may change them, and that would never end.
juce::String deviceKey(const DeviceSnapshot&, const Wanted&);

// Output-capable devices except the mic (for the sink picker).
std::vector<mac::DeviceInfo> sinkCandidates(const std::vector<mac::DeviceInfo>& all, const juce::String& micUid);
// Auto listen only makes sense when other apps can read the sink: it has input channels (BlackHole/Loopback yes, speakers no).
// shortcut: per device, not per channel pair; upgrade if a device exposes inputs unrelated to its outputs.
bool autoAvailable(const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid);
// Status/inspector warning for the sink ("" = none): real output without inputs -> feedback hint; Bluetooth -> latency hint; both joined by " | ".
juce::String sinkWarning(const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid, bool bluetooth);
// The sink decideDevices would pick ignoring mic fallback: preferred if output-capable and not the mic, else first "BlackHole", else "".
juce::String resolveSink(const std::vector<mac::DeviceInfo>& all, const juce::String& preferred, const juce::String& micUid);
// True when a device named "BlackHole" exists (same test the sink fallback uses); drives the Output screen's Install BlackHole button.
bool hasBlackHole(const std::vector<mac::DeviceInfo>& all);
// {"1-2","3-4",...}; an odd last channel is labelled alone ("5").
juce::StringArray channelPairLabels(int numOutputChannels);
}
