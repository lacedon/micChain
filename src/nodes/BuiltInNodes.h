#pragma once
#include "engine/NodeRegistry.h"

namespace micchain
{
// Registers every built-in node ("gain", later gate/eq/compressor/limiter). Called once by NodeRegistry::builtIn().
void registerBuiltInNodes(NodeRegistry&);
}
