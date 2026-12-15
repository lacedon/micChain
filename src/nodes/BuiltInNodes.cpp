#include "BuiltInNodes.h"
#include "CompressorNode.h"
#include "GainNode.h"
#include "GateNode.h"
namespace micchain
{
void registerBuiltInNodes(NodeRegistry& r)
{
    r.registerNode("gain", "Gain", [] { return std::make_unique<GainNode>(); });
    r.registerNode("gate", "Noise Gate", [] { return std::make_unique<GateNode>(); });
    r.registerNode("compressor", "Compressor", [] { return std::make_unique<CompressorNode>(); });
}
}
