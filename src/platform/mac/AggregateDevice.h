#pragma once
#include <juce_core/juce_core.h>
#include <memory>
#include <vector>

namespace micchain::mac
{
struct DeviceInfo { juce::String uid, name; int numInputChannels = 0, numOutputChannels = 0; };

// All CoreAudio devices (including other aggregates) except MicChain's own. Devices without a UID or name are skipped.
std::vector<DeviceInfo> listDevices();
// The same with MicChain's own, which macOS lists to the process that made it (to wait for its create and destroy).
std::vector<DeviceInfo> listAllDevices();
std::vector<DeviceInfo> withoutOwnAggregates(std::vector<DeviceInfo>);
// UID of the first device whose name contains "BlackHole"; empty if none.
juce::String findBlackHoleUid();

// UID of the system default input device; empty if none.
juce::String findDefaultInputUid();
// kAudioDevicePropertyLatency (+ first stream's latency) and SafetyOffset, in samples; zeros if the device is unknown.
struct DeviceLatency { int latency = 0, safetyOffset = 0; };
DeviceLatency queryLatency(const juce::String& uid, bool input);

// True if the device's transport type is Bluetooth/BluetoothLE; false for unknown uids.
bool isBluetooth(const juce::String& uid);

inline constexpr const char* aggregateUidPrefix = "com.micchain.aggregate."; // then a unique id
struct Config { juce::String inputUid, sinkUid, monitorUid; /* monitorUid optional (empty = none) */ };

struct SubDeviceSpec { juce::String uid; bool driftCompensation = false; };

// Pure, hardware-free description of the aggregate to create.
struct Description
{
    juce::String uid, name;
    bool isPrivate = false;
    juce::String masterUid;                 // clock master
    std::vector<SubDeviceSpec> subDevices;  // order: input, sink (BlackHole by default), [monitor]
};
// Generates a fresh unique uid on every call.
Description buildDescription(const Config&);

class AggregateDevice
{
public:
    // Returns nullptr and sets `error` (non-empty) on failure.
    static std::unique_ptr<AggregateDevice> create(const Config&, juce::String& error);
    ~AggregateDevice();                     // destroys the aggregate
    AggregateDevice(const AggregateDevice&) = delete;
    AggregateDevice& operator=(const AggregateDevice&) = delete;

    const juce::String& uid() const;
    unsigned int audioObjectId() const;     // AudioObjectID
    // Sub-device UIDs as reported by CoreAudio (kAudioAggregateDevicePropertyFullSubDeviceList).
    juce::StringArray subDeviceUids() const;

private:
    AggregateDevice() = default;
    struct Impl; std::unique_ptr<Impl> impl;
};
}
