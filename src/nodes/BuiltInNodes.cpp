#include "BuiltInNodes.h"
#include "GainNode.h"
namespace micchain
{
void registerBuiltInNodes(NodeRegistry& r)
{
    r.registerNode("gain", "Gain", [] { return std::make_unique<GainNode>(); });
}
}
