#pragma once
#include "adapters/Delta.h"

class QWidget;
class QImage;
namespace zx {
void showDeltaDialog(QWidget* parent,const Assembly&,const Build&,int selected);
QImage deltaSheet(const Delta&);
void testDeltaDialog(const QString& picture={},bool sheet=false);
}
