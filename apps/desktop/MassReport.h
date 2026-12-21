#pragma once
#include "adapters/Assembly.h"
class QWidget;

namespace zx {
void showMassReport(QWidget* parent,const Assembly& data,const QJsonObject& report,
                    const QString& screenshot={});
}
