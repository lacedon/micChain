#pragma once
#include "engine/Chain.h"
#include "engine/NodeRegistry.h"

namespace micchain
{
// Registers every built-in node ("gain", later gate/eq/compressor/limiter). Called once by NodeRegistry::builtIn().
void registerBuiltInNodes(NodeRegistry&);
// Gain -> Gate -> EQ -> Compressor -> Limiter, built from the registry ids. Not yet prepared.
std::unique_ptr<Chain> makeDefaultChain(const NodeRegistry&);
}
