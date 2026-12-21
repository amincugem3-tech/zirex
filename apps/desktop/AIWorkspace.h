#pragma once
#include "adapters/Assembly.h"
#include <optional>

class QWidget;

namespace zx {
// An explicit user choice returns a detached copy of the exact reviewed data.
std::optional<Assembly> aiWorkspace(QWidget* parent,const Assembly& current,const Build& model);
void testAIWorkspace(const QString& screenshot={});
}
