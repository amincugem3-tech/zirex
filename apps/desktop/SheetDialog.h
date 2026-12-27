#pragma once
#include "adapters/Assembly.h"
#include <optional>

class QWidget;

namespace zx {
std::optional<Assembly> sheetDialog(QWidget* parent,const Assembly& current,const Build& model,int index);
void testSheetDialog(const QString& picture={});
}
