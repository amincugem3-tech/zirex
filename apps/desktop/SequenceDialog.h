#pragma once
#include "adapters/Assembly.h"
class QWidget;
namespace zx {
void sequenceDialog(QWidget* parent,const Assembly& a,const Build& model);
void testSequenceDialog(const QString& picture={});
}
