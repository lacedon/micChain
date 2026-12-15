#include "engine/Routing.h"
namespace micchain
{
Routing computeRouting(int micIn, int micOut, int bhOut)
{
    Routing r;
    r.inputChannel = micIn > 0 ? 0 : -1;
    for (int i = 0; i < bhOut && i < 2; ++i) r.outputChannels.push_back(micOut + i);
    return r;
}
}
