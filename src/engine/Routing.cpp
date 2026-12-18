#include "engine/Routing.h"
namespace micchain
{
Routing computeRouting(int micIn, int micOut, int sinkOut, int monOut, int first)
{
    Routing r;
    r.inputChannel = micIn > 0 ? 0 : -1;
    if (first < 0 || first >= sinkOut) first = 0;
    for (int i = first; i < sinkOut && i < first + 2; ++i) r.outputChannels.push_back(micOut + i);
    for (int i = 0; i < monOut && i < 2; ++i) r.monitorChannels.push_back(micOut + sinkOut + i);
    return r;
}
}
