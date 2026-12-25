#include <catch2/catch_test_macros.hpp>
#include <juce_events/juce_events.h>
#include <atomic>
#include <thread>
#include <unistd.h>
#include "PumpUntil.h"
#include "platform/mac/BlackHoleConsumers.h"

using namespace micchain::mac;

static void pump(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

TEST_CASE("consumerPresent: table")
{
    constexpr unsigned bh = 77, other = 5; constexpr pid_t self = 100;
    struct Row { const char* name; std::vector<ProcessInfo> procs; bool expect; };
    const Row rows[] = {
        { "empty", {}, false },
        { "other app reading BlackHole", { { 200, true, { bh } } }, true },
        { "found among several inputs", { { 200, true, { other, bh } } }, true },
        { "own process excluded", { { self, true, { bh } } }, false },
        { "own excluded but other present", { { self, true, { bh } }, { 300, true, { bh } } }, true },
        { "not running input ignored", { { 200, false, { bh } } }, false },
        { "other device only", { { 200, true, { other } } }, false },
        { "running input but no devices", { { 200, true, {} } }, false },
    };
    for (auto& r : rows) { INFO(r.name); CHECK(consumerPresent(r.procs, self, bh) == r.expect); }
}

TEST_CASE("snapshotProcesses: real CoreAudio call returns processes without crashing")
{
    auto procs = snapshotProcesses();
    CHECK(procs.size() >= 1);
    for (auto& p : procs) CHECK(p.pid > 0);
    CHECK_FALSE(consumerPresent(procs, getpid(), 0xFFFFFFF0u)); // no such device
}

TEST_CASE("ConsumerWatcher: burst of events -> one re-check, delivered on the message thread")
{
    std::atomic<int> probes { 0 }; std::vector<bool> got; std::atomic<bool> onMsg { true };
    ConsumerWatcher w("none", [&](bool c) { got.push_back(c); onMsg = onMsg && juce::MessageManager::getInstance()->isThisTheMessageThread(); },
                      { 100, 60000, [&] { ++probes; return true; } });
    int base = probes;
    std::thread([&] { for (int i = 0; i < 10; ++i) w.notifyForTest(); }).join();
    CHECK(got.empty());                  // debounced
    CHECK(pumpUntil([&] { return !got.empty(); }));
    pump(200);                           // a second re-check would come now
    REQUIRE(got.size() == 1);
    CHECK(got[0] == true);
    CHECK(probes - base == 1);
    CHECK(onMsg);
}

TEST_CASE("ConsumerWatcher: fires only when the value changes")
{
    std::atomic<bool> present { false }; std::atomic<int> probes { 0 }; std::vector<bool> got;
    ConsumerWatcher w("none", [&](bool c) { got.push_back(c); }, { 50, 60000, [&] { ++probes; return present.load(); } });
    auto recheck = [&] { const int n = probes; w.notifyForTest(); REQUIRE(pumpUntil([&] { return probes > n; })); };
    recheck();
    CHECK(got.empty());                  // false -> false
    present = true;  recheck();
    recheck();                           // true -> true
    present = false; recheck();
    CHECK(got == std::vector<bool> { true, false });
}

TEST_CASE("ConsumerWatcher: safety timer re-checks without any event")
{
    std::atomic<bool> present { false }; std::atomic<int> probes { 0 }; std::vector<bool> got;
    ConsumerWatcher w("none", [&](bool c) { got.push_back(c); }, { 50, 200, [&] { ++probes; return present.load(); } });
    present = true;
    CHECK(pumpUntil([&] { return probes >= 3; })); // it keeps re-checking, and reports the change once
    CHECK(got == std::vector<bool> { true });
}

TEST_CASE("ConsumerWatcher: destroyed before debounce fires -> no callback")
{
    int calls = 0;
    {
        ConsumerWatcher w("none", [&](bool) { ++calls; }, { 200, 60000, [] { return true; } });
        w.notifyForTest();
    }
    pump(500);
    CHECK(calls == 0);
}

TEST_CASE("ConsumerWatcher: real detection with unknown BlackHole uid is safe and reports no consumer")
{
    int calls = 0;
    {
        ConsumerWatcher w("no-such-device-uid", [&](bool) { ++calls; }, { 50, 200 });
        w.notifyForTest(); pump(500);
    }
    CHECK(calls == 0);
}

TEST_CASE("consumerLabel: bundle id, pid fallback, empty without consumer (developer-added)")
{
    CHECK(consumerLabel({ { 200, true, { 7 }, "com.x.app" } }, 100, 7) == "com.x.app");
    CHECK(consumerLabel({ { 200, true, { 7 } } }, 100, 7) == "pid 200");
    CHECK(consumerLabel({ { 100, true, { 7 }, "self" } }, 100, 7).empty());
}
