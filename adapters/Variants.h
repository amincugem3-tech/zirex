#pragma once
#include "Parameters.h"

namespace zx {
// Each candidate has a name and a values array of independent {name,value}
// overrides. A pair is optional (two one-based component IDs, or both zero).
Assembly applyVariant(const Assembly& source,const QJsonArray& values);
QJsonObject evaluateVariants(const Assembly& source,const QJsonArray& variants,int a=0,int b=0);
void writeVariantsCsv(const QString& path,const QJsonObject& report);
void addBuildMetrics(QJsonObject& row,const Build& model);
}
