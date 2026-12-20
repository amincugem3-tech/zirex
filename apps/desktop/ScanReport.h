#pragma once
#include "adapters/Assembly.h"
class QWidget;
namespace zx {
// Return the selected JSON row, or an empty object when dismissed.
QJsonObject showScan(QWidget* parent,const Assembly& data,const QJsonObject& report,
                     const QString& screenshot={});
void writeScanCsv(const Assembly& data,const QJsonObject& report,const QString& path);
}
