#pragma once
#include <vector>
namespace micchain
{
struct Routing { int inputChannel = -1; std::vector<int> outputChannels; std::vector<int> monitorChannels; };

// Aggregate layout: sub-devices ordered input(mic), sink (BlackHole by default), [monitor]. Channels of an aggregate are
// concatenated in that order, so mic input channel 0 is aggregate input 0, and sink (BlackHole by default) L/R sit
// after the mic's output channels. Returns inputChannel -1 if the mic has no inputs, and only the
// sink channels that exist (0, 1 or 2 of them).
Routing computeRouting(int micInputChannels, int micOutputChannels, int sinkOutputChannels,
                       int monitorOutputChannels = 0, int sinkFirstChannel = 0);
// sinkFirstChannel (0-based) picks the sink pair; clamped to the sink (no second channel -> mono; out of range -> 0).
// monitorChannels: up to 2 indices after the sink (BlackHole by default) sub-device outputs (aggregate order input, sink, monitor).
}
