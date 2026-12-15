#pragma once
namespace micchain
{
// All device figures are in samples at `sampleRate`. Input and output buffers each count once.
struct LatencyInputs
{
    int inputDeviceLatency = 0, inputSafetyOffset = 0, outputDeviceLatency = 0, outputSafetyOffset = 0;
    int bufferSize = 64;
    double sampleRate = 48000.0;
    int nodeLatencySamples = 0;

    double totalMs() const;
    bool overBudget() const;   // total > 10 ms
};
}
