#pragma once
#include "adapters/Assembly.h"

class QWidget;

namespace zx {
// index is a zero-based initial selection, or -1 for the complete assembly.
void showSectionDialog(QWidget* parent,const Assembly& a,const Build& b,int index,
                       const QString& screenshot={});
}
