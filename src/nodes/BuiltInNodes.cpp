#include "BuiltInNodes.h"
#include "CompressorNode.h"
#include "EqNode.h"
#include "GainNode.h"
#include "GateNode.h"
#include "LimiterNode.h"
namespace micchain
{
void registerBuiltInNodes(NodeRegistry& r)
{
    r.registerNode("gain", "Gain", [] { return std::make_unique<GainNode>(); });
    r.registerNode("gate", "Noise Gate", [] { return std::make_unique<GateNode>(); });
    r.registerNode("compressor", "Compressor", [] { return std::make_unique<CompressorNode>(); });
    r.registerNode("limiter", "Limiter", [] { return std::make_unique<LimiterNode>(); });
    r.registerNode("eq", "EQ", [] { return std::make_unique<EqNode>(); });
}
}
