#pragma once
#include "adapters/Assembly.h"

class QWidget;
class QImage;
namespace zx {
void showFitDialog(QWidget* parent,const Assembly&,const Build&,int selected);
QImage fitSheet(const Build&,const QJsonObject& report);
void testFitDialog(const QString& picture={},bool sheet=false);
}
