#pragma once
#include "adapters/Assembly.h"
#include <optional>

class QWidget;
namespace zx {
std::optional<Assembly> compareWallSizes(QWidget* parent,const Assembly& a,int id,double lower,double upper,bool surface=false);
void testWallSizes(const QString& picture={},bool surface=false);
}
