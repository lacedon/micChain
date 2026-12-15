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
    const mac::DeviceInfo* bh = nullptr;
    for (auto& d : now.devices) if (isBlackHole(d)) { bh = &d; break; }
    if (bh == nullptr) return stop("BlackHole not found");

    auto* mic = find(now, wanted.preferredInputUid);
    if (!usable(mic)) mic = find(now, now.defaultInputUid);
    if (!usable(mic)) return stop("No microphone");

    if (mic->uid == active.inputUid && bh->uid == active.blackHoleUid && active.aggregateAlive) return {};
    Action a; a.kind = Action::Kind::Rebuild; a.inputUid = mic->uid; a.blackHoleUid = bh->uid;
    return a;
}
}
