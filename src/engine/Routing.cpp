#include "engine/Routing.h"
namespace micchain
{
Routing computeRouting(int micIn, int micOut, int sinkOut, int monOut)
{
    Routing r;
    r.inputChannel = micIn > 0 ? 0 : -1;
    for (int i = 0; i < sinkOut && i < 2; ++i) r.outputChannels.push_back(micOut + i);
    for (int i = 0; i < monOut && i < 2; ++i) r.monitorChannels.push_back(micOut + sinkOut + i);
    return r;
}
}
