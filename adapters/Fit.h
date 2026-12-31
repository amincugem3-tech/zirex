#pragma once
#include "FitScan.h"

namespace zx {
// All four IDs refer to one assembly pose. Signed diameter deviations use
// micrometres, expansion is in ppm/K, and all reported lengths use mm unless named Um.
QJsonObject evaluateFit(const QJsonObject& pair,const QJsonObject& settings={});
QJsonObject fitReport(const Assembly& a,const Build& b,const QJsonObject& request);
void exportFit(const QJsonObject& report,const QString& path);
}
