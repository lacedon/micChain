#include "engine/Latency.h"
namespace micchain
{
static double totalSamples(const LatencyInputs& l)
{
    return 2.0 * l.bufferSize + l.inputDeviceLatency + l.inputSafetyOffset + l.outputDeviceLatency
           + l.outputSafetyOffset + l.nodeLatencySamples;
}
double LatencyInputs::totalMs() const { return totalSamples(*this) * 1000.0 / sampleRate; }
// Compared in integer-exact form so exactly 10 ms is not "over".
bool LatencyInputs::overBudget() const { return totalSamples(*this) * 1000.0 > 10.0 * sampleRate; }
}
