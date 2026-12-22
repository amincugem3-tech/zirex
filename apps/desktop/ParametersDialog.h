#pragma once
#include "adapters/Assembly.h"
#include <optional>

class QWidget;

namespace zx {
std::optional<Assembly> parametersDialog(QWidget* parent,const Assembly& current,const Build& model,int index);
void testParametersDialog(const QString& picture={});
}
