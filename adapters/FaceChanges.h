#pragma once
#include "Assembly.h"

namespace zx {
inline constexpr int faceChangeLimit=2048;
// A geometric correspondence in world space, not persistent topology IDs.
// Counts of unmatched faces include unsupported surfaces and ambiguous matches.
QJsonObject faceChanges(const Geometry& before,const Geometry& after,double toleranceMm);
// Reclassify the measured rows without rerunning the geometric search.
void updateFaceTolerance(QJsonObject& changes,double toleranceMm);
}
