#pragma once
#include "Assembly.h"

namespace zx {
// One-based component IDs, zero for all. The IDs restrict the respective
// roles. Results describe candidates in the current assembly pose in world mm.
QJsonObject scanFits(const Assembly& a,const Build& b,int holeId=0,int shaftId=0);
}
