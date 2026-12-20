#pragma once
#include "ports/Geometry.h"
#include <QString>

namespace zx {
// Local millimetres. Closure is implicit, and positive offsets expand the boundary.
// Returns the number of closed DXF polylines, including any holes or split loops.
int exportProfileDxf(const std::vector<Vec>& points, double offsetMm, const QString& path);
}
