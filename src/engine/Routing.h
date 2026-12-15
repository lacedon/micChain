#pragma once
#include <vector>
namespace micchain
{
struct Routing { int inputChannel = -1; std::vector<int> outputChannels; std::vector<int> monitorChannels; };

// Aggregate layout: sub-devices ordered input(mic), BlackHole, [monitor]. Channels of an aggregate are
// concatenated in that order, so mic input channel 0 is aggregate input 0, and BlackHole L/R sit
// after the mic's output channels. Returns inputChannel -1 if the mic has no inputs, and only the
// BlackHole channels that exist (0, 1 or 2 of them).
Routing computeRouting(int micInputChannels, int micOutputChannels, int blackHoleOutputChannels,
                       int monitorOutputChannels = 0);
// monitorChannels: up to 2 indices after the BlackHole sub-device's outputs (aggregate order input, BlackHole, monitor).
}
