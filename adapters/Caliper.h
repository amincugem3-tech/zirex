#pragma once
#include "Assembly.h"

namespace zx {
// All component and face numbers are one-based within the current build.
// Coordinates and distances use world mm. Inputs must share a coordinate system.
QJsonObject describeFace(const Geometry&,int face);
QJsonObject measureFaces(const Geometry& a,int faceA,const Geometry& b,int faceB);
QJsonObject caliperReport(const Assembly& assembly,const Build& build,
                          int idA,int faceA,int idB,int faceB);
void setCaliperTolerance(QJsonObject& report,double nominalMm,double toleranceMm);
void exportCaliper(const QJsonObject& report,const QString& path);
}
