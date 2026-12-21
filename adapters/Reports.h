#pragma once
#include "Assembly.h"

namespace zx {
void writeScanCsv(const Assembly& data,const QJsonObject& report,const QString& path);
void writeStudyCsv(const QString& file,const QJsonObject& report);
QString componentChanges(const Assembly& current,const Build& before,
                         const Assembly& proposed,const Build& after,size_t index);
}
