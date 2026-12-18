#pragma once
#include "ports/Geometry.h"
#include <QString>

namespace zx {
void configureResources();
std::filesystem::path nativePath(const QString& path);
void exportFile(const QString& path,const Geometry& g,const Part* part=nullptr,
                unsigned rgb=0x5C84A6,bool dimensioned=false);
}
