#pragma once
#include "Assembly.h"

namespace zx {
double solidBoxGap(const Geometry& a,const Geometry& b);
// All unordered component pairs at their saved placements. Component IDs are
// one-based. A partial result is explicitly marked complete=false.
QJsonObject scanAssembly(const Assembly& a, const Build& b, double clearanceMm);
}
