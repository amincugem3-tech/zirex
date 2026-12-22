#pragma once
#include "adapters/Assembly.h"
#include <optional>

class QWidget;

namespace zx {
std::optional<Assembly> variantsDialog(QWidget* parent,const Assembly& current,const Build& model,int index);
void testVariantsDialog(const QString& picture={});
}
