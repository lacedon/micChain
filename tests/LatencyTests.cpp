#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include "engine/Latency.h"
using namespace micchain;
using Catch::Matchers::WithinAbs;

TEST_CASE("latency: 64 samples @48k, no device latency = 2.67 ms (in+out buffers)")
{
    LatencyInputs l; l.bufferSize = 64;
    CHECK_THAT(l.totalMs(), WithinAbs(2.6667, 0.01));
    CHECK_FALSE(l.overBudget());
}
TEST_CASE("latency: 128 samples @48k = 5.33 ms")
{
    LatencyInputs l; l.bufferSize = 128;
    CHECK_THAT(l.totalMs(), WithinAbs(5.3333, 0.01));
}
TEST_CASE("latency: device latency, safety offsets and node latency are summed")
{
    LatencyInputs l; l.bufferSize = 64;
    l.inputDeviceLatency = 48; l.inputSafetyOffset = 48; l.outputDeviceLatency = 24; l.outputSafetyOffset = 24; l.nodeLatencySamples = 48;
    // 128 buffers + 48+48 input + 24+24 output + 48 node = 320 samples = 6.667 ms
    CHECK_THAT(l.totalMs(), WithinAbs(6.6667, 0.01));
}
TEST_CASE("latency: honours sample rate")
{
    LatencyInputs l; l.bufferSize = 96; l.sampleRate = 96000.0;
    CHECK_THAT(l.totalMs(), WithinAbs(2.0, 0.01));
}
TEST_CASE("latency: over budget only above 10 ms")
{
    LatencyInputs l; l.bufferSize = 128;
    l.inputDeviceLatency = 1000; // 128*2+1000 = 1256 samples = 26.2 ms
    CHECK(l.overBudget());
    LatencyInputs exact; exact.bufferSize = 0; exact.nodeLatencySamples = 480; // exactly 10 ms
    CHECK_FALSE(exact.overBudget());
    exact.nodeLatencySamples = 481;
    CHECK(exact.overBudget());
}
