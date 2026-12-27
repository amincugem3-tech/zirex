#pragma once
#include "adapters/Assembly.h"
class QWidget;
namespace zx {
QString motionDialog(QWidget* parent,const Assembly& a,const Build& model,int initial);
void testMotionDialog(const QString& picture={});
}
