#pragma once
#include "adapters/Assembly.h"

class QWidget;
class QImage;
namespace zx {
void showCaliperDialog(QWidget* parent,const Assembly&,const Build&,int selected);
QImage caliperSheet(const Build&,const QJsonObject& report);
void testCaliperDialog(const QString& picture={},bool sheet=false);
}
