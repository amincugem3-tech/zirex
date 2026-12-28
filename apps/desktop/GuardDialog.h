#pragma once
#include "adapters/Sequence.h"

class QWidget;

namespace zx {
// Optional part indices are zero-based. Returns a probe time in seconds or -1.
double guardDialog(QWidget* parent,const Assembly&,const Sequence&,int a=-1,int b=-1,double clearance=0,
                   double toleranceMs=1,int pairBudget=512);
void testGuardDialog(const QString& picture={});
}
