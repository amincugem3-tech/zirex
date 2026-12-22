#pragma once
#include "adapters/Assembly.h"
#include <optional>

class QWidget;

namespace zx {
std::optional<Assembly> patternDialog(QWidget* parent,const Assembly& current,const Build& model,int index);
void testPatternDialog(const QString& picture={});
}
