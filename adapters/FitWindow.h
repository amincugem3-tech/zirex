#pragma once
#include "Fit.h"

namespace zx {
// Temperature endpoints are signed changes from the same reference. The
// limits apply to nearest-side clearance, as in evaluateFit. The suggested
// adjustment changes only the nominal bore diameter and never edits the CAD.
QJsonObject evaluateFitWindow(const QJsonObject& pair,const QJsonObject& settings);
QJsonObject fitWindowReport(const Assembly& a,const Build& b,const QJsonObject& request);
void exportFitWindow(const QJsonObject& report,const QString& path);
}
