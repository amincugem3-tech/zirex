#pragma once
#include "Assembly.h"

namespace zx {
// C++ component indices start at zero. Study both endpoints and the intervening
// uniform samples. The input assembly and current positions remain unchanged.
QJsonObject travelStudy(const Assembly& input,const Build& initial,
                        int joint,int moving,int fixed,int samples);
}
