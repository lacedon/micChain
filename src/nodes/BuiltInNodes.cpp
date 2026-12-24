#include "BuiltInNodes.h"
#include "CompressorNode.h"
#include "DeEsserNode.h"
#include "EqNode.h"
#include "GainNode.h"
#include "GateNode.h"
#include "LimiterNode.h"
#include "PitchNode.h"
namespace micchain
{
void registerBuiltInNodes(NodeRegistry& r)
{
    r.registerNode("gain", "Gain", [] { return std::make_unique<GainNode>(); });
    r.registerNode("gate", "Noise Gate", [] { return std::make_unique<GateNode>(); });
    r.registerNode("compressor", "Compressor", [] { return std::make_unique<CompressorNode>(); });
    r.registerNode("limiter", "Limiter", [] { return std::make_unique<LimiterNode>(); });
    r.registerNode("eq", "EQ", [] { return std::make_unique<EqNode>(); });
    r.registerNode("deesser", "De-esser", [] { return std::make_unique<DeEsserNode>(); });
    r.registerNode("pitch", "Pitch Shift", [] { return std::make_unique<PitchNode>(); });
}
}
namespace micchain
{
std::unique_ptr<Chain> makeDefaultChain(const NodeRegistry& r)
{
    std::vector<std::unique_ptr<NodeBase>> nodes;
    for (auto id : { "gain", "gate", "eq", "compressor", "limiter" })
        if (auto n = r.create(id)) nodes.push_back(std::move(n));
    return std::make_unique<Chain>(std::move(nodes));
}
}
