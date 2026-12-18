#pragma once
#include <sys/types.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace micchain::mac
{
struct ProcessInfo { pid_t pid = 0; bool isRunningInput = false; std::vector<unsigned int> inputDeviceIds; std::string bundleId; };

// True if any process other than `self` is running input and has `bhId` among its input devices.
bool consumerPresent(const std::vector<ProcessInfo>& procs, pid_t self, unsigned int bhId);
// Bundle id (or pid if none) of the first such consumer; empty if none.
std::string consumerLabel(const std::vector<ProcessInfo>& procs, pid_t self, unsigned int bhId);
// Real CoreAudio process objects (kAudioHardwarePropertyProcessObjectList). Never throws; empty if the API fails.
std::vector<ProcessInfo> snapshotProcesses();

struct ConsumerWatcherOptions { int debounceMs = 150, safetyMs = 3000; std::function<bool()> probe; };

// Watches for "another app reads from BlackHole". onChange(bool) fires on the JUCE message thread, only when the value differs from the
// last delivered one (initially false). Events (HAL listeners, notifyForTest) are debounced into ONE re-check; a safety timer re-checks
// every safetyMs even without events. `probe` (tests) replaces snapshot+consumerPresent; null = real detection of `bhUid`.
class ConsumerWatcher
{
public:
    ConsumerWatcher(std::string bhUid, std::function<void(bool)> onChange, ConsumerWatcherOptions = {});
    ~ConsumerWatcher();                    // unregisters everything; pending callback is cancelled
    ConsumerWatcher(const ConsumerWatcher&) = delete;
    ConsumerWatcher& operator=(const ConsumerWatcher&) = delete;
    void notifyForTest();                  // same path as a real event; any thread
private:
    struct Impl; std::unique_ptr<Impl> impl;
};
}
