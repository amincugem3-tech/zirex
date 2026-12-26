#pragma once
#include "Assembly.h"

namespace zx {
// Validated component, local XY in millimetres. Nominal operation outlines
// remain independent even when they overlap or extend past the stock.
void writeCutLayout(const Component& part,const QString& path);
}
