#include "platform/mac/BlackHoleConsumers.h"
#include "platform/mac/DeviceWatcher.h"
#include <juce_events/juce_events.h>
#include <CoreAudio/CoreAudio.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>

namespace micchain::mac
{
namespace
{
AudioObjectPropertyAddress addr(AudioObjectPropertySelector s, AudioObjectPropertyScope sc = kAudioObjectPropertyScopeGlobal)
{ return { s, sc, kAudioObjectPropertyElementMain }; }

std::vector<AudioObjectID> idList(AudioObjectID o, AudioObjectPropertySelector s, AudioObjectPropertyScope sc = kAudioObjectPropertyScopeGlobal)
{
    auto a = addr(s, sc);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(o, &a, 0, nullptr, &size) != noErr || size == 0) return {};
    std::vector<AudioObjectID> v(size / sizeof(AudioObjectID));
    if (AudioObjectGetPropertyData(o, &a, 0, nullptr, &size, v.data()) != noErr) return {};
    v.resize(size / sizeof(AudioObjectID));
    return v;
}
UInt32 u32(AudioObjectID o, AudioObjectPropertySelector s)
{ UInt32 v = 0, size = sizeof(v); auto a = addr(s); AudioObjectGetPropertyData(o, &a, 0, nullptr, &size, &v); return v; }

std::string bundleIdOf(AudioObjectID o)
{
    CFStringRef cf = nullptr; UInt32 size = sizeof(cf); auto a = addr(kAudioProcessPropertyBundleID);
    if (AudioObjectGetPropertyData(o, &a, 0, nullptr, &size, &cf) != noErr || cf == nullptr) return {};
    char buf[256] = {};
    CFStringGetCString(cf, buf, sizeof(buf), kCFStringEncodingUTF8);
    CFRelease(cf);
    return buf;
}

// Listener procs only get an id; they look it up here, so a late event after destruction finds nothing (same pattern as DeviceWatcher).
struct Core { std::function<void()> arm; /* message thread only; emptied on destruction */ };
std::mutex registryMutex;
std::map<uintptr_t, std::weak_ptr<Core>> registry;
uintptr_t nextId = 1;

void postNotify(const std::shared_ptr<Core>& core) { juce::MessageManager::callAsync([core] { if (core->arm) core->arm(); }); }

OSStatus listener(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* clientData)
{
    std::shared_ptr<Core> core;
    { std::lock_guard<std::mutex> l(registryMutex); auto it = registry.find((uintptr_t) clientData); if (it != registry.end()) core = it->second.lock(); }
    if (core != nullptr) postNotify(core);
    return noErr;
}
}

bool consumerPresent(const std::vector<ProcessInfo>& procs, pid_t self, unsigned int bhId)
{
    return std::any_of(procs.begin(), procs.end(), [&](const ProcessInfo& p)
    { return p.pid != self && p.isRunningInput && std::find(p.inputDeviceIds.begin(), p.inputDeviceIds.end(), bhId) != p.inputDeviceIds.end(); });
}

std::string consumerLabel(const std::vector<ProcessInfo>& procs, pid_t self, unsigned int bhId)
{
    for (auto& p : procs)
        if (consumerPresent({ p }, self, bhId)) return p.bundleId.empty() ? "pid " + std::to_string(p.pid) : p.bundleId;
    return {};
}

std::vector<ProcessInfo> snapshotProcesses()
{
    std::vector<ProcessInfo> out;
    for (auto o : idList(kAudioObjectSystemObject, kAudioHardwarePropertyProcessObjectList))
    {
        ProcessInfo p;
        p.pid = (pid_t) u32(o, kAudioProcessPropertyPID);
        p.isRunningInput = u32(o, kAudioProcessPropertyIsRunningInput) != 0;
        p.inputDeviceIds = idList(o, kAudioProcessPropertyDevices, kAudioObjectPropertyScopeInput);
        if (p.isRunningInput) p.bundleId = bundleIdOf(o);
        if (p.pid > 0) out.push_back(std::move(p));
    }
    return out;
}

struct ConsumerWatcher::Impl
{
    struct SafetyTimer : juce::Timer { std::function<void()> f; void timerCallback() override { f(); } };
    struct DebounceTimer : juce::Timer { std::function<void()> f; void timerCallback() override { stopTimer(); f(); } };

    Impl(std::string uid, std::function<void(bool)> cb, ConsumerWatcherOptions o)
        : bhUid(std::move(uid)), onChange(std::move(cb)), opts(std::move(o)), core(std::make_shared<Core>())
    {
        { std::lock_guard<std::mutex> l(registryMutex); regId = nextId++; registry[regId] = core; }
        debounce.f = [this] { check(); };
        safety.f = [this] { check(); };
        core->arm = [this] { debounce.startTimer(opts.debounceMs); }; // restarting = debounce
        for (auto sel : { kAudioHardwarePropertyProcessObjectList, kAudioHardwarePropertyDevices })
        { auto a = addr(sel); AudioObjectAddPropertyListener(kAudioObjectSystemObject, &a, listener, (void*) regId); }
        if (!opts.probe) rewatchProcesses();
        safety.startTimer(opts.safetyMs);
    }
    ~Impl()
    {
        for (auto sel : { kAudioHardwarePropertyProcessObjectList, kAudioHardwarePropertyDevices })
        { auto a = addr(sel); AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &a, listener, (void*) regId); }
        unwatchProcesses();
        { std::lock_guard<std::mutex> l(registryMutex); registry.erase(regId); }
        core->arm = nullptr; // queued async blocks see this and do nothing
        debounce.stopTimer(); safety.stopTimer();
    }
    void unwatchProcesses()
    {
        for (auto o : watched)
            for (auto sel : { kAudioProcessPropertyIsRunningInput, kAudioProcessPropertyDevices })
            { auto a = addr(sel, kAudioObjectPropertyScopeWildcard); AudioObjectRemovePropertyListener(o, &a, listener, (void*) regId); }
        watched.clear();
    }
    // Per-process 'pir?' / 'pdv#' listeners; re-added whenever the process list ('prs#') changed.
    void rewatchProcesses()
    {
        auto now = idList(kAudioObjectSystemObject, kAudioHardwarePropertyProcessObjectList);
        if (now == watched) return;
        unwatchProcesses();
        for (auto o : now)
            for (auto sel : { kAudioProcessPropertyIsRunningInput, kAudioProcessPropertyDevices })
            { auto a = addr(sel, kAudioObjectPropertyScopeWildcard); AudioObjectAddPropertyListener(o, &a, listener, (void*) regId); }
        watched = std::move(now);
    }
    bool detect()
    {
        if (opts.probe) return opts.probe();
        rewatchProcesses();
        const auto ids = objectIdsForUids({ bhUid });
        return !ids.empty() && consumerPresent(snapshotProcesses(), getpid(), ids[0]);
    }
    void check()
    {
        const bool now = detect();
        if (now == last) return;
        last = now;
        if (onChange) onChange(now);
    }

    std::string bhUid;
    std::function<void(bool)> onChange;
    ConsumerWatcherOptions opts;
    std::shared_ptr<Core> core;
    uintptr_t regId = 0;
    std::vector<AudioObjectID> watched;
    bool last = false;
    DebounceTimer debounce;
    SafetyTimer safety;
};

ConsumerWatcher::ConsumerWatcher(std::string uid, std::function<void(bool)> cb, ConsumerWatcherOptions o)
    : impl(std::make_unique<Impl>(std::move(uid), std::move(cb), std::move(o))) {}
ConsumerWatcher::~ConsumerWatcher() = default;
void ConsumerWatcher::notifyForTest() { postNotify(impl->core); }
}
