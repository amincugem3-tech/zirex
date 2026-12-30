#pragma once
#include "adapters/Assembly.h"
#include "adapters/Wall.h"
#include <optional>

class QWidget;
class QImage;
namespace zx {
std::optional<Assembly> showWallDialog(QWidget* parent,const Assembly&,const Build&,int selected);
QImage wallSheet(Body body,const QString& name,int id,const WallAnalysis&);
void testWallDialog(const QString& picture={},bool sheet=false,bool surface=false);
}
