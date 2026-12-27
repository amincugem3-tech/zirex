#pragma once
#include "adapters/Assembly.h"
#include <optional>

class QWidget;

namespace zx {
// One-based component id or zero for the assembly. Offsets are world mm.
std::optional<double> chooseSectionSample(QWidget* parent,const Assembly& a,const Build& b,
                                          const QString& axis,int id,const QString& screenshot={});
}
