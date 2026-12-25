#include "AggregateDevice.h"
#import <CoreAudio/CoreAudio.h>
#import <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <chrono>
#include <thread>

namespace micchain::mac
{
namespace
{
AudioObjectPropertyAddress addr(AudioObjectPropertySelector s, AudioObjectPropertyScope sc = kAudioObjectPropertyScopeGlobal)
{
    return { s, sc, kAudioObjectPropertyElementMain };
}

juce::String toJuce(CFStringRef s)
{
    std::vector<char> buf((size_t) CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8) + 1);
    return CFStringGetCString(s, buf.data(), (CFIndex) buf.size(), kCFStringEncodingUTF8) ? juce::String::fromUTF8(buf.data()) : juce::String();
}

// Returns an owned CFString (caller releases) or nullptr.
CFStringRef getString(AudioObjectID id, AudioObjectPropertySelector sel)
{
    auto a = addr(sel);
    CFStringRef s = nullptr; UInt32 sz = sizeof(s);
    return AudioObjectGetPropertyData(id, &a, 0, nullptr, &sz, &s) == noErr ? s : nullptr;
}

juce::String getJuceString(AudioObjectID id, AudioObjectPropertySelector sel)
{
    juce::String r;
    if (auto s = getString(id, sel)) { r = toJuce(s); CFRelease(s); }
    return r;
}

std::vector<AudioObjectID> allDeviceIds()
{
    auto a = addr(kAudioHardwarePropertyDevices);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &a, 0, nullptr, &size) != noErr) return {};
    std::vector<AudioObjectID> ids(size / sizeof(AudioObjectID));
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &size, ids.data()) != noErr) return {};
    return ids;
}

int channelCount(AudioObjectID id, AudioObjectPropertyScope scope)
{
    auto a = addr(kAudioDevicePropertyStreamConfiguration, scope);
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(id, &a, 0, nullptr, &size) != noErr || size == 0) return 0;
    std::vector<char> buf(size);
    auto* list = reinterpret_cast<AudioBufferList*>(buf.data());
    if (AudioObjectGetPropertyData(id, &a, 0, nullptr, &size, list) != noErr) return 0;
    int n = 0;
    for (UInt32 i = 0; i < list->mNumberBuffers; ++i) n += (int) list->mBuffers[i].mNumberChannels;
    return n;
}

juce::StringArray readSubDevices(AudioObjectID id, OSStatus& st)
{
    juce::StringArray out;
    auto a = addr(kAudioAggregateDevicePropertyFullSubDeviceList);
    CFArrayRef arr = nullptr; UInt32 sz = sizeof(arr);
    st = AudioObjectGetPropertyData(id, &a, 0, nullptr, &sz, &arr);
    if (st != noErr || ! arr) return out;
    for (CFIndex i = 0; i < CFArrayGetCount(arr); ++i)
        out.add(toJuce((CFStringRef) CFArrayGetValueAtIndex(arr, i)));
    CFRelease(arr);
    return out;
}

CFStringRef cf(const juce::String& s) { return CFStringCreateWithCString(nullptr, s.toRawUTF8(), kCFStringEncodingUTF8); }

void setKey(CFMutableDictionaryRef d, CFStringRef k, CFTypeRef v) { CFDictionarySetValue(d, k, v); }
void setKeyStr(CFMutableDictionaryRef d, const char* k, CFTypeRef v) { auto key = CFStringCreateWithCString(nullptr, k, kCFStringEncodingUTF8); setKey(d, key, v); CFRelease(key); }
}

std::vector<DeviceInfo> listAllDevices()
{
    std::vector<DeviceInfo> out;
    for (auto id : allDeviceIds())
    {
        DeviceInfo d;
        d.uid = getJuceString(id, kAudioDevicePropertyDeviceUID);
        d.name = getJuceString(id, kAudioObjectPropertyName);
        if (d.uid.isEmpty() || d.name.isEmpty()) continue;
        d.numInputChannels = channelCount(id, kAudioObjectPropertyScopeInput);
        d.numOutputChannels = channelCount(id, kAudioObjectPropertyScopeOutput);
        out.push_back(std::move(d));
    }
    return out;
}

std::vector<DeviceInfo> withoutOwnAggregates(std::vector<DeviceInfo> devices)
{
    std::erase_if(devices, [](auto& d) { return d.uid.startsWith(aggregateUidPrefix); });
    return devices;
}

std::vector<DeviceInfo> listDevices() { return withoutOwnAggregates(listAllDevices()); }

juce::String findDefaultInputUid()
{
    auto a = addr(kAudioHardwarePropertyDefaultInputDevice);
    AudioObjectID id = kAudioObjectUnknown; UInt32 sz = sizeof(id);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &sz, &id) != noErr || id == kAudioObjectUnknown) return {};
    return getJuceString(id, kAudioDevicePropertyDeviceUID);
}

DeviceLatency queryLatency(const juce::String& uid, bool input)
{
    const auto scope = input ? kAudioObjectPropertyScopeInput : kAudioObjectPropertyScopeOutput;
    for (auto id : allDeviceIds())
    {
        if (getJuceString(id, kAudioDevicePropertyDeviceUID) != uid) continue;
        auto get = [&](AudioObjectPropertySelector sel) {
            auto a = addr(sel, scope); UInt32 v = 0, sz = sizeof(v);
            return AudioObjectGetPropertyData(id, &a, 0, nullptr, &sz, &v) == noErr ? (int) v : 0;
        };
        // Stream latency is separate from the device figure; the first stream's is included when present.
        int streamLat = 0;
        auto sa = addr(kAudioDevicePropertyStreams, scope); UInt32 ssz = 0;
        if (AudioObjectGetPropertyDataSize(id, &sa, 0, nullptr, &ssz) == noErr && ssz >= sizeof(AudioObjectID))
        {
            std::vector<AudioObjectID> st(ssz / sizeof(AudioObjectID));
            if (AudioObjectGetPropertyData(id, &sa, 0, nullptr, &ssz, st.data()) == noErr)
            {
                auto la = addr(kAudioStreamPropertyLatency); UInt32 v = 0, sz = sizeof(v);
                if (AudioObjectGetPropertyData(st[0], &la, 0, nullptr, &sz, &v) == noErr) streamLat = (int) v;
            }
        }
        return { get(kAudioDevicePropertyLatency) + streamLat, get(kAudioDevicePropertySafetyOffset) };
    }
    return {};
}

bool isBluetooth(const juce::String& uid)
{
    for (auto id : allDeviceIds())
    {
        if (getJuceString(id, kAudioDevicePropertyDeviceUID) != uid) continue;
        auto a = addr(kAudioDevicePropertyTransportType); UInt32 t = 0, sz = sizeof(t);
        return AudioObjectGetPropertyData(id, &a, 0, nullptr, &sz, &t) == noErr
            && (t == kAudioDeviceTransportTypeBluetooth || t == kAudioDeviceTransportTypeBluetoothLE);
    }
    return false;
}

juce::String findBlackHoleUid()
{
    for (auto& d : listDevices())
        if (d.name.contains("BlackHole")) return d.uid;
    return {};
}

Description buildDescription(const Config& c)
{
    Description d;
    const auto id = juce::Uuid().toString();
    d.uid = aggregateUidPrefix + id;
    d.name = "MicChain Aggregate " + id.substring(0, 8); // unique: JUCE looks devices up by name
    d.isPrivate = true;
    d.masterUid = c.inputUid;
    d.subDevices = { { c.inputUid, false }, { c.sinkUid, true } };
    if (c.monitorUid.isNotEmpty()) d.subDevices.push_back({ c.monitorUid, true });
    return d;
}

// HAL device-list updates lag create/destroy; poll (bounded) until `uid` is present with channels, or absent.
void waitForListing(const juce::String& uid, bool present)
{
    for (int i = 0; i < 100; ++i)
    {
        const auto devs = listAllDevices(); // listDevices never has the aggregate
        const auto it = std::find_if(devs.begin(), devs.end(), [&](auto& d) { return d.uid == uid; });
        if (present ? (it != devs.end() && it->numInputChannels > 0 && it->numOutputChannels > 0) : it == devs.end()) return;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

struct AggregateDevice::Impl
{
    AudioObjectID id = kAudioObjectUnknown;
    juce::String uid;
};

std::unique_ptr<AggregateDevice> AggregateDevice::create(const Config& c, juce::String& error)
{
    error.clear();
    auto devs = listDevices();
    auto exists = [&](const juce::String& u) { for (auto& d : devs) if (d.uid == u) return true; return false; };
    if (! exists(c.inputUid)) { error = "Input device not found: '" + c.inputUid + "'"; return nullptr; }
    if (! exists(c.sinkUid)) { error = "BlackHole device not found: '" + c.sinkUid + "'"; return nullptr; }
    if (c.inputUid == c.sinkUid) { error = "Input and BlackHole must be different devices"; return nullptr; }
    if (c.monitorUid.isNotEmpty())
    {
        if (! exists(c.monitorUid)) { error = "Monitor device not found: '" + c.monitorUid + "'"; return nullptr; }
        if (c.monitorUid == c.inputUid) { error = "Monitor and Input must be different devices"; return nullptr; }
        if (c.monitorUid == c.sinkUid) { error = "Monitor and BlackHole must be different devices"; return nullptr; }
    }

    auto desc = buildDescription(c);
    auto dict = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    auto subs = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks);
    int one = 1;
    auto cfOne = CFNumberCreate(nullptr, kCFNumberIntType, &one);

    auto put = [&](const char* k, const juce::String& v) { auto s = cf(v); setKeyStr(dict, k, s); CFRelease(s); };
    put(kAudioAggregateDeviceUIDKey, desc.uid);
    put(kAudioAggregateDeviceNameKey, desc.name);
    put(kAudioAggregateDeviceMainSubDeviceKey, desc.masterUid);
    setKeyStr(dict, kAudioAggregateDeviceIsPrivateKey, cfOne);
    for (auto& s : desc.subDevices)
    {
        auto sd = CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        auto u = cf(s.uid);
        setKeyStr(sd, kAudioSubDeviceUIDKey, u);
        CFRelease(u);
        if (s.driftCompensation) setKeyStr(sd, kAudioSubDeviceDriftCompensationKey, cfOne);
        CFArrayAppendValue(subs, sd);
        CFRelease(sd);
    }
    setKeyStr(dict, kAudioAggregateDeviceSubDeviceListKey, subs);

    AudioObjectID id = kAudioObjectUnknown;
    OSStatus st = AudioHardwareCreateAggregateDevice(dict, &id);
    CFRelease(subs); CFRelease(cfOne); CFRelease(dict);
    if (st != noErr) { error = "AudioHardwareCreateAggregateDevice failed, OSStatus " + juce::String((int) st); return nullptr; }

    std::unique_ptr<AggregateDevice> dev(new AggregateDevice);
    dev->impl = std::make_unique<Impl>();
    dev->impl->id = id;
    dev->impl->uid = desc.uid;

    // The sub-device list is populated asynchronously; poll briefly.
    const auto expected = (int) desc.subDevices.size();
    OSStatus rd = noErr;
    for (int i = 0; i < 100 && (readSubDevices(id, rd).size() < expected); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (rd != noErr) { error = "Reading aggregate sub-device list failed, OSStatus " + juce::String((int) rd); return nullptr; }
    if (readSubDevices(id, rd).size() < expected)
    {
        error = "Aggregate device created but sub-devices did not appear";
        return nullptr; // destructor destroys it
    }
    waitForListing(desc.uid, true);
    return dev;
}

AggregateDevice::~AggregateDevice()
{
    if (impl && impl->id != kAudioObjectUnknown)
    {
        [[maybe_unused]] auto st = AudioHardwareDestroyAggregateDevice(impl->id);
        jassert(st == noErr);
        waitForListing(impl->uid, false);
    }
}

const juce::String& AggregateDevice::uid() const { return impl->uid; }
unsigned int AggregateDevice::audioObjectId() const { return impl->id; }

juce::StringArray AggregateDevice::subDeviceUids() const
{
    OSStatus st;
    return readSubDevices(impl->id, st);
}
}
