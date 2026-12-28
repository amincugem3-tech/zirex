#pragma once
#include "adapters/Sequence.h"
class QWidget;

namespace zx {
// Return the selected clip time in seconds, or -1 if dismissed.
double traceDialog(QWidget* parent,const Assembly&,const Sequence&,int defaultJoint0);
void testTraceDialog(const QString& picture={});
}
