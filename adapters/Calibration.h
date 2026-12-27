#pragma once
#include "ports/Mechanics.h"

namespace zx {
// Invert the sum of neutral-axis bend allowances for a single effective K.
double calibratedK(const Feature& feature,double blankLengthMm);
}
