#pragma once
#include "Assembly.h"
#include <QJsonArray>

namespace zx {
void writeScanCsv(const Assembly& data,const QJsonObject& report,const QString& path);
void writeStudyCsv(const QString& file,const QJsonObject& report);
QJsonArray cutChanges(const Assembly& current,const Assembly& proposed);
QJsonArray equationChanges(const Assembly& current,const Assembly& proposed);
QString componentChanges(const Assembly& current,const Build& before,
                         const Assembly& proposed,const Build& after,size_t index);
}
