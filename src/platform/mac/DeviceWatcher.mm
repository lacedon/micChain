#include "platform/mac/DeviceWatcher.h"
#include <juce_events/juce_events.h>
#import <AppKit/AppKit.h>
#include <CoreAudio/CoreAudio.h>
#include <atomic>
#include <map>
#include <mutex>

namespace micchain::mac
{
namespace
{
// Listener procs only get an id; they look it up here, so a late event after destruction finds nothing.
struct Core { std::atomic<bool> woke { false }; std::function<void()> arm; /* message thread only; emptied on destruction */ };
std::mutex registryMutex;
std::map<uintptr_t, std::weak_ptr<Core>> registry;
uintptr_t nextId = 1;

void postNotify(const std::shared_ptr<Core>& core);

OSStatus listener(AudioObjectID, UInt32, const AudioObjectPropertyAddress*, void* clientData)
{
    std::shared_ptr<Core> core;
    { std::lock_guard<std::mutex> l(registryMutex); auto it = registry.find((uintptr_t) clientData); if (it != registry.end()) core = it->second.lock(); }
    if (core != nullptr) postNotify(core);
    return noErr;
}
AudioObjectPropertyAddress addr(AudioObjectPropertySelector s) { return { s, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain }; }
}

struct DeviceWatcher::Impl : private juce::Timer
{
    Impl(std::function<void()> cb, int ms) : onChange(std::move(cb)), debounceMs(ms), core(std::make_shared<Core>())
    {
        core->arm = [this] { startTimer(debounceMs); }; // restarting = debounce
        { std::lock_guard<std::mutex> l(registryMutex); regId = nextId++; registry[regId] = core; }
        for (auto sel : { kAudioHardwarePropertyDevices, kAudioHardwarePropertyDefaultInputDevice })
        { auto a = addr(sel); AudioObjectAddPropertyListener(kAudioObjectSystemObject, &a, listener, (void*) regId); }

        auto nc = [NSWorkspace sharedWorkspace].notificationCenter;
        auto c = core;
        sleepToken = [[nc addObserverForName:NSWorkspaceWillSleepNotification object:nil queue:nil usingBlock:^(NSNotification*) { postNotify(c); }] retain];
        wakeToken = [[nc addObserverForName:NSWorkspaceDidWakeNotification object:nil queue:nil usingBlock:^(NSNotification*) { c->woke = true; postNotify(c); }] retain];
    }
    ~Impl() override
    {
        for (auto sel : { kAudioHardwarePropertyDevices, kAudioHardwarePropertyDefaultInputDevice })
        { auto a = addr(sel); AudioObjectRemovePropertyListener(kAudioObjectSystemObject, &a, listener, (void*) regId); }
        watch({});
        auto nc = [NSWorkspace sharedWorkspace].notificationCenter;
        [nc removeObserver:sleepToken]; [nc removeObserver:wakeToken];
        [sleepToken release]; [wakeToken release];
        { std::lock_guard<std::mutex> l(registryMutex); registry.erase(regId); }
        core->arm = nullptr; // queued async blocks see this and do nothing
        stopTimer();
    }
    void watch(const std::vector<unsigned int>& ids)
    {
        for (auto o : watched) { auto a = addr(kAudioDevicePropertyDeviceIsAlive); AudioObjectRemovePropertyListener(o, &a, listener, (void*) regId); }
        watched.clear();
        for (auto o : ids)
        {
            auto a = addr(kAudioDevicePropertyDeviceIsAlive);
            if (AudioObjectAddPropertyListener(o, &a, listener, (void*) regId) == noErr) watched.push_back(o);
        }
    }
    void timerCallback() override { stopTimer(); if (onChange) onChange(); }

    std::function<void()> onChange;
    int debounceMs;
    std::shared_ptr<Core> core;
    uintptr_t regId = 0;
    std::vector<unsigned int> watched;
    id sleepToken = nil, wakeToken = nil;
};

namespace { void postNotify(const std::shared_ptr<Core>& core)
{
    juce::MessageManager::callAsync([core] { if (core->arm) core->arm(); });
} }

DeviceWatcher::DeviceWatcher(std::function<void()> onChange, int debounceMs) : impl(std::make_unique<Impl>(std::move(onChange), debounceMs)) {}
DeviceWatcher::~DeviceWatcher() = default;
void DeviceWatcher::watchSubDevices(const std::vector<unsigned int>& ids) { impl->watch(ids); }
void DeviceWatcher::notifyForTest() { postNotify(impl->core); }
bool DeviceWatcher::takeWoke() { return impl->core->woke.exchange(false); }
bool DeviceWatcher::woke() const { return impl->core->woke; }

std::vector<unsigned int> objectIdsForUids(const std::vector<std::string>& uids)
{
    std::vector<unsigned int> out;
    for (auto& u : uids)
    {
        CFStringRef cf = CFStringCreateWithCString(nullptr, u.c_str(), kCFStringEncodingUTF8);
        AudioObjectID dev = kAudioObjectUnknown;
        auto a = addr(kAudioHardwarePropertyTranslateUIDToDevice);
        UInt32 size = sizeof(dev);
        if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, sizeof(cf), &cf, &size, &dev) == noErr && dev != kAudioObjectUnknown) out.push_back(dev);
        CFRelease(cf);
    }
    return out;
}

bool deviceIsAlive(unsigned int o)
{
    UInt32 alive = 0, size = sizeof(alive);
    auto a = addr(kAudioDevicePropertyDeviceIsAlive);
    return AudioObjectGetPropertyData(o, &a, 0, nullptr, &size, &alive) == noErr && alive != 0;
}
}
