#pragma once
#include "Assembly.h"

namespace zx {
// One editable length parameter (mm) varied from the same source assembly.
// Indices in the results and the selection API are one-based input positions.
QJsonObject fitStudy(const Assembly& source, const QJsonObject& request);
// Rebuild and recheck the selected row. A failed or ineligible row throws.
Assembly fitStudyCandidate(const Assembly& source, const QJsonObject& request, int index);
void exportFitStudy(const QJsonObject& report, const QString& path);
}
