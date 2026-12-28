#pragma once
#include "adapters/Sequence.h"
class QWidget;

namespace zx {
// Return a measured time in seconds, or -1 on cancel.
double sweepDialog(QWidget* parent,const Assembly&,const Sequence&);
void testSweepDialog(const QString& picture={});
}
