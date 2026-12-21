#pragma once
#include "adapters/Assembly.h"
class QWidget;

namespace zx {
// Return the zero-based sample to preview, or -1 on cancel or screenshot.
int showStudyReport(QWidget* parent,const Assembly& data,const QJsonObject& report,
                    const QString& screenshot={});
}
