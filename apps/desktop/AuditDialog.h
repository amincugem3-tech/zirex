#pragma once
#include "adapters/Sequence.h"

class QWidget;

namespace zx {
// Return the selected clip time in seconds, or -1 on cancel.
double auditDialog(QWidget* parent,const Assembly&,const Sequence&);
void testAuditDialog(const QString& picture={});
}
