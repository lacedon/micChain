#include "engine/DeviceDecision.h"
namespace micchain
{
namespace
{
const mac::DeviceInfo* find(const DeviceSnapshot& s, const juce::String& uid)
{
    if (uid.isEmpty()) return nullptr;
    for (auto& d : s.devices) if (d.uid == uid) return &d;
    return nullptr;
}
bool isBlackHole(const mac::DeviceInfo& d) { return d.name.contains("BlackHole"); }
bool usable(const mac::DeviceInfo* d) { return d != nullptr && !isBlackHole(*d) && d->numInputChannels > 0; }
Action stop(const char* text) { Action a; a.kind = Action::Kind::Stop; a.errorText = text; return a; }
}

Action decideDevices(const DeviceSnapshot& now, const Wanted& wanted, const Active& active)
{
    const mac::DeviceInfo* sink = nullptr;
    for (auto& d : now.devices) if (isBlackHole(d)) { sink = &d; break; }
    if (sink == nullptr) return stop("BlackHole not found");

    auto* mic = find(now, wanted.preferredInputUid);
    if (!usable(mic)) mic = find(now, now.defaultInputUid);
    if (!usable(mic)) return stop("No microphone");

    // Optional: a missing/duplicate monitor is dropped, never an error.
    auto* mon = find(now, wanted.monitorUid);
    const juce::String monUid = mon != nullptr && mon != mic && mon != sink ? mon->uid : juce::String();

    if (mic->uid == active.inputUid && sink->uid == active.sinkUid && monUid == active.monitorUid && active.aggregateAlive) return {};
    Action a; a.kind = Action::Kind::Rebuild; a.inputUid = mic->uid; a.sinkUid = sink->uid; a.monitorUid = monUid;
    return a;
}
}
