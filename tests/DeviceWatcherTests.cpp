#include <catch2/catch_test_macros.hpp>
#include <juce_events/juce_events.h>
#include <atomic>
#include <thread>
#include "PumpUntil.h"
#include "platform/mac/DeviceWatcher.h"

using namespace micchain::mac;

static void pump(int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

TEST_CASE("DeviceWatcher: burst coalesces into one callback")
{
    int calls = 0;
    DeviceWatcher w([&] { ++calls; }, 100);
    for (int i = 0; i < 10; ++i) w.notifyForTest();
    CHECK(calls == 0);                  // debounced, not immediate
    CHECK(pumpUntil([&] { return calls > 0; }));
    pump(300);
    CHECK(calls == 1);                  // nothing extra
}

TEST_CASE("DeviceWatcher: separated events fire separately")
{
    int calls = 0;
    DeviceWatcher w([&] { ++calls; }, 100);
    w.notifyForTest();
    REQUIRE(pumpUntil([&] { return calls == 1; }));
    w.notifyForTest();
    CHECK(pumpUntil([&] { return calls == 2; }));
}

TEST_CASE("DeviceWatcher: callback runs on message thread even if notified from another thread")
{
    std::atomic<bool> onMsg { false }; int calls = 0;
    DeviceWatcher w([&] { ++calls; onMsg = juce::MessageManager::getInstance()->isThisTheMessageThread(); }, 100);
    std::thread([&] { w.notifyForTest(); w.notifyForTest(); }).join();
    CHECK(pumpUntil([&] { return calls > 0; }));
    pump(200);                          // a second callback would come now
    CHECK(calls == 1);
    CHECK(onMsg);
}

TEST_CASE("DeviceWatcher: destroyed before debounce fires -> no callback")
{
    int calls = 0;
    {
        DeviceWatcher w([&] { ++calls; }, 200);
        w.notifyForTest();
    }
    pump(500);
    CHECK(calls == 0);
}

TEST_CASE("DeviceWatcher: watchSubDevices with bogus ids is safe")
{
    int calls = 0;
    DeviceWatcher w([&] { ++calls; }, 100);
    w.watchSubDevices({ 0xFFFFFFF0u });
    w.watchSubDevices({});
    w.notifyForTest();
    CHECK(pumpUntil([&] { return calls == 1; }));
}
