#pragma once
#include "adapters/Assembly.h"
#include <optional>

class QWidget;
class QImage;
namespace zx {
std::optional<Assembly> fitStudyDialog(QWidget* parent, const Assembly& source, const Build& model, int selected);
QImage fitStudySheet(const QJsonObject& report);
void testFitStudyDialog(const QString& path={}, bool sheet=false);
}
