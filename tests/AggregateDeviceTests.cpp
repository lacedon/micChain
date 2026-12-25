#include <catch2/catch_test_macros.hpp>
#include <CoreAudio/CoreAudio.h>
#include <set>
#include "platform/mac/AggregateDevice.h"

using namespace micchain::mac;

namespace
{
// Independent of the module under test, so a stub can't make hardware tests skip.
bool hasBlackHole()
{
    AudioObjectPropertyAddress a { kAudioHardwarePropertyDevices, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    UInt32 size = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &a, 0, nullptr, &size) != noErr) return false;
    std::vector<AudioObjectID> ids(size / sizeof(AudioObjectID));
    AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &size, ids.data());
    for (auto id : ids)
    {
        AudioObjectPropertyAddress n { kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
        CFStringRef s = nullptr; UInt32 sz = sizeof(s);
        if (AudioObjectGetPropertyData(id, &n, 0, nullptr, &sz, &s) == noErr && s)
        {
            bool m = CFStringFind(s, CFSTR("BlackHole"), 0).location != kCFNotFound;
            CFRelease(s);
            if (m) return true;
        }
    }
    return false;
}

juce::String defaultInputUid()
{
    AudioObjectPropertyAddress a { kAudioHardwarePropertyDefaultInputDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    AudioObjectID id = kAudioObjectUnknown; UInt32 sz = sizeof(id);
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &a, 0, nullptr, &sz, &id) != noErr || id == kAudioObjectUnknown) return {};
    AudioObjectPropertyAddress u { kAudioDevicePropertyDeviceUID, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    CFStringRef s = nullptr; sz = sizeof(s);
    if (AudioObjectGetPropertyData(id, &u, 0, nullptr, &sz, &s) != noErr || !s) return {};
    char buf[512] {};
    CFStringGetCString(s, buf, sizeof(buf), kCFStringEncodingUTF8);
    CFRelease(s);
    return juce::String::fromUTF8(buf);
}

const DeviceInfo* find(const std::vector<DeviceInfo>& v, const juce::String& uid)
{
    for (auto& d : v) if (d.uid == uid) return &d;
    return nullptr;
}

const SubDeviceSpec* sub(const Description& d, const juce::String& uid)
{
    for (auto& s : d.subDevices) if (s.uid == uid) return &s;
    return nullptr;
}
}

TEST_CASE("buildDescription: private, mic is master without drift comp, BlackHole drift comp")
{
    auto d = buildDescription({ "mic-uid", "bh-uid", {} });
    REQUIRE(d.isPrivate);
    REQUIRE(d.masterUid == "mic-uid");
    REQUIRE(d.uid.isNotEmpty());
    REQUIRE(d.name.isNotEmpty());
    REQUIRE(d.subDevices.size() == 2);
    REQUIRE(d.subDevices[0].uid == "mic-uid");   // order: input, BlackHole
    REQUIRE(d.subDevices[1].uid == "bh-uid");
    REQUIRE_FALSE(sub(d, "mic-uid")->driftCompensation);
    REQUIRE(sub(d, "bh-uid")->driftCompensation);
}

TEST_CASE("buildDescription: monitor device is added last with drift comp")
{
    auto d = buildDescription({ "mic-uid", "bh-uid", "mon-uid" });
    REQUIRE(d.subDevices.size() == 3);
    REQUIRE(d.subDevices[2].uid == "mon-uid");
    REQUIRE(d.masterUid == "mic-uid");
    REQUIRE_FALSE(sub(d, "mic-uid")->driftCompensation);
    REQUIRE(sub(d, "bh-uid")->driftCompensation);
    REQUIRE(sub(d, "mon-uid")->driftCompensation);
}

TEST_CASE("buildDescription: generated UIDs are unique per call")
{
    std::set<std::string> uids;
    for (int i = 0; i < 50; ++i)
    {
        auto u = buildDescription({ "m", "b", {} }).uid;
        REQUIRE(u.isNotEmpty());
        uids.insert(u.toStdString());
    }
    REQUIRE(uids.size() == 50);
}

TEST_CASE("AggregateDevice::create: invalid input UID fails with an error", "[hardware]")
{
    if (! hasBlackHole()) SKIP("BlackHole not installed");
    juce::String err;
    auto dev = AggregateDevice::create({ "no-such-device-uid", findBlackHoleUid(), {} }, err);
    REQUIRE(dev == nullptr);
    REQUIRE(err.isNotEmpty());
}

TEST_CASE("AggregateDevice::create: duplicate UIDs are rejected", "[hardware]")
{
    if (! hasBlackHole()) SKIP("BlackHole not installed");
    auto mic = defaultInputUid();
    if (mic.isEmpty()) SKIP("no default input device");
    auto bh = findBlackHoleUid();
    if (mic == bh) SKIP("default input is BlackHole");
    for (auto cfg : { Config { bh, bh, {} }, Config { mic, bh, mic }, Config { mic, bh, bh } })
    {
        juce::String err;
        REQUIRE(AggregateDevice::create(cfg, err) == nullptr);
        REQUIRE(err.isNotEmpty());
    }
}

TEST_CASE("withoutOwnAggregates drops MicChain's own devices only")
{
    const auto out = withoutOwnAggregates({ { "mic", "Mic" }, { juce::String(aggregateUidPrefix) + "1234", "MicChain Aggregate 1234" },
                                            { "userAggregate", "MicChain Aggregate of mine" } });
    REQUIRE(out.size() == 2);
    CHECK(out[0].uid == "mic");
    CHECK(out[1].uid == "userAggregate");
}

TEST_CASE("listDevices / findBlackHoleUid see BlackHole", "[hardware]")
{
    if (! hasBlackHole()) SKIP("BlackHole not installed");
    auto uid = findBlackHoleUid();
    REQUIRE(uid.isNotEmpty());
    auto devs = listDevices();
    auto* bh = find(devs, uid);
    REQUIRE(bh != nullptr);
    REQUIRE(bh->name.containsIgnoreCase("BlackHole"));
}

TEST_CASE("AggregateDevice: create appears in device list, destroy removes it", "[hardware]")
{
    if (! hasBlackHole()) SKIP("BlackHole not installed");
    auto mic = defaultInputUid();
    if (mic.isEmpty()) SKIP("no default input device");
    auto bhUid = findBlackHoleUid();
    REQUIRE(bhUid.isNotEmpty());
    if (mic == bhUid) SKIP("default input is BlackHole");

    juce::String err;
    auto dev = AggregateDevice::create({ mic, bhUid, {} }, err);
    INFO(err);
    REQUIRE(dev != nullptr);
    REQUIRE(err.isEmpty());
    auto uid = dev->uid();
    REQUIRE(uid.isNotEmpty());
    REQUIRE(dev->audioObjectId() != 0);

    auto devs = listAllDevices();
    auto* info = find(devs, uid);
    REQUIRE(info != nullptr);
    REQUIRE(info->numInputChannels > 0);
    REQUIRE(info->numOutputChannels > 0);
    REQUIRE(find(listDevices(), uid) == nullptr); // never offered to the user

    auto subs = dev->subDeviceUids();
    REQUIRE(subs.contains(mic));
    REQUIRE(subs.contains(bhUid));
    REQUIRE(subs.size() == 2);

    AudioObjectPropertyAddress ma { kAudioAggregateDevicePropertyMainSubDevice, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    CFStringRef mainUid = nullptr; UInt32 msz = sizeof(mainUid);
    REQUIRE(AudioObjectGetPropertyData(dev->audioObjectId(), &ma, 0, nullptr, &msz, &mainUid) == noErr);
    REQUIRE(mainUid != nullptr);
    char mbuf[512] {};
    CFStringGetCString(mainUid, mbuf, sizeof(mbuf), kCFStringEncodingUTF8);
    CFRelease(mainUid);
    REQUIRE(juce::String::fromUTF8(mbuf) == mic);

    dev.reset();
    REQUIRE(find(listAllDevices(), uid) == nullptr);
}
