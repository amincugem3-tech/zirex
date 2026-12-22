#pragma once
#include "Agent.h"
#include "adapters/Variants.h"

namespace zx::ai {
Json variantProperties();
Json variantResults(const Assembly& source,const Json& args);
}
