#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace micchain::mac
{
// AudioObjectIDs of the devices with these UIDs (unknown UIDs are skipped); alive = kAudioDevicePropertyDeviceIsAlive.
std::vector<unsigned int> objectIdsForUids(const std::vector<std::string>& uids);
bool deviceIsAlive(unsigned int audioObjectId);

// Listens for CoreAudio device list / default input / sub-device-alive changes and system sleep/wake.
// Any burst of events yields ONE onChange call on the JUCE message thread after `debounceMs`.
class DeviceWatcher
{
public:
    explicit DeviceWatcher(std::function<void()> onChange, int debounceMs = 400);
    ~DeviceWatcher();                       // unregisters everything; pending callback is cancelled
    DeviceWatcher(const DeviceWatcher&) = delete;
    DeviceWatcher& operator=(const DeviceWatcher&) = delete;

    // (Re)registers kAudioDevicePropertyDeviceIsAlive listeners on these AudioObjectIDs (replaces previous set).
    void watchSubDevices(const std::vector<unsigned int>& audioObjectIds);
    // Same path a real event takes; callable from any thread.
    void notifyForTest();
    // True once after each system wake (the aggregate may be dead then); clears the flag.
    bool takeWoke();
    bool woke() const; // the same without clearing it

private:
    struct Impl; std::unique_ptr<Impl> impl;
};
}
