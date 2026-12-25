#include "engine/DeviceDecision.h"
#include <algorithm>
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
Action stop(const char* text) { Action a; a.kind = Action::Kind::Stop; a.errorText = text; return a; }
}

Action decideDevices(const DeviceSnapshot& now, const Wanted& wanted, const Active& active)
{
    const mac::DeviceInfo* bh = nullptr;
    for (auto& d : now.devices) if (isBlackHole(d)) { bh = &d; break; }
    const auto* pref = find(now, wanted.sinkUid);
    if (pref != nullptr && pref->numOutputChannels <= 0) pref = nullptr;

    const mac::DeviceInfo* sink = nullptr;
    const mac::DeviceInfo* mic = nullptr;
    // Try the preferred sink first; if it leaves no mic (it is the only mic), fall back to BlackHole.
    for (auto* cand : { pref, bh })
    {
        if (cand == nullptr) continue;
        auto usable = [&](const mac::DeviceInfo* d) { return d != nullptr && d != cand && d->numInputChannels > 0; };
        auto* m = find(now, wanted.preferredInputUid);
        if (!usable(m)) m = find(now, now.defaultInputUid);
        if (usable(m)) { sink = cand; mic = m; break; }
        if (sink == nullptr) sink = cand; // remember for error choice
        if (wanted.preferredInputUid.isEmpty()) break; // Default never moves the output
    }
    if (sink == nullptr) return stop("No output device");
    if (mic == nullptr)
    {
        if (wanted.preferredInputUid.isEmpty() && now.defaultInputUid == sink->uid) return stop("the Mac's default input is MicChain's output");
        return stop("No microphone");
    }

    // Optional: a missing/duplicate monitor is dropped, never an error.
    auto* mon = find(now, wanted.monitorUid);
    const juce::String monUid = mon != nullptr && mon != mic && mon != sink ? mon->uid : juce::String();

    if (mic->uid == active.inputUid && sink->uid == active.sinkUid && monUid == active.monitorUid && active.aggregateAlive) return {};
    Action a; a.kind = Action::Kind::Rebuild; a.inputUid = mic->uid; a.sinkUid = sink->uid; a.monitorUid = monUid;
    return a;
}

juce::String savedDeviceUid(const juce::var& v)
{
    const auto uid = v.toString();
    return uid.startsWith(mac::aggregateUidPrefix) ? juce::String() : uid;
}

juce::String deviceKey(const DeviceSnapshot& now, const Wanted& wanted)
{
    juce::StringArray parts;
    for (auto& d : now.devices)
        if (!d.uid.startsWith(mac::aggregateUidPrefix)) parts.add(d.uid + (d.numInputChannels > 0 ? " in" : "") + (d.numOutputChannels > 0 ? " out" : ""));
    parts.sort(false);
    parts.addArray({ now.defaultInputUid, wanted.preferredInputUid, wanted.monitorUid, wanted.sinkUid });
    return parts.joinIntoString("\n");
}

std::vector<mac::DeviceInfo> sinkCandidates(const std::vector<mac::DeviceInfo>& all, const juce::String& micUid)
{
    std::vector<mac::DeviceInfo> r;
    for (auto& d : all) if (d.numOutputChannels > 0 && d.uid != micUid) r.push_back(d);
    return r;
}

bool autoAvailable(const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid)
{
    for (auto& d : all) if (d.uid == sinkUid) return d.numInputChannels > 0;
    return false;
}

juce::String sinkWarning(const std::vector<mac::DeviceInfo>& all, const juce::String& sinkUid, bool bluetooth)
{
    juce::StringArray w;
    for (auto& d : all)
        if (d.uid == sinkUid)
        {
            if (d.numInputChannels <= 0) w.add("Output goes to a real device - watch for feedback if the mic can hear it");
            if (bluetooth) w.add("Bluetooth output adds latency to the main path");
        }
    return w.joinIntoString(" | ");
}

juce::String resolveSink(const std::vector<mac::DeviceInfo>& all, const juce::String& preferred, const juce::String& micUid)
{
    for (auto& d : all) if (d.uid == preferred && preferred.isNotEmpty() && d.numOutputChannels > 0 && d.uid != micUid) return d.uid;
    for (auto& d : all) if (isBlackHole(d)) return d.uid;
    return {};
}

bool hasBlackHole(const std::vector<mac::DeviceInfo>& all)
{
    return std::any_of(all.begin(), all.end(), isBlackHole);
}

MicGate micGate(mac::MicAccess access)
{
    switch (access)
    {
        case mac::MicAccess::notDetermined: return { true, "Waiting for microphone access" };
        case mac::MicAccess::denied:        return { false, "Error: microphone access is off" };
        case mac::MicAccess::restricted:    return { false, "Error: microphone access is restricted on this Mac" };
        case mac::MicAccess::authorized:    break;
    }
    return {};
}

void MicWatch::set(mac::MicAccess reading)
{
    if (reading != access) asked = false;
    access = reading;
    doubt = false;
}

bool MicWatch::ask()
{
    if (!micGate(access).ask || asked) return false;
    return asked = true;
}

bool MicWatch::due(juce::uint32 now, bool running, float inputPeak)
{
    // A denied app gets exact zeros, so a signal proves access without the 13-17 ms read on the message thread.
    const bool calm = access == mac::MicAccess::authorized && !doubt;
    if (calm && running && inputPeak > 0.f) return false; // with no audio (Auto waiting) nothing proves it: read
    if (now - lastTick < (calm ? 4000u : 1000u)) return false; // 4 s + 1 s to confirm = removal seen within 5 s
    lastTick = now;
    return true;
}

bool MicWatch::poll(mac::MicAccess reading)
{
    if (reading == access) { doubt = false; return false; }
    if (access == mac::MicAccess::authorized && !doubt) { doubt = true; return false; }
    set(reading);
    return true;
}

juce::StringArray channelPairLabels(int n)
{
    juce::StringArray r;
    for (int i = 1; i <= n; i += 2) r.add(i + 1 <= n ? juce::String(i) + "-" + juce::String(i + 1) : juce::String(i));
    return r;
}
}
