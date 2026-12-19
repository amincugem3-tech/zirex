#pragma once
#include "ports/Geometry.h"
#include <QString>

namespace zx {
struct SheetPart {
    const Geometry* shape;
    QString name;
    unsigned rgb;
};
// Synchronous export. All shapes use their assembled world coordinates in mm.
void writeAssemblySheet(const std::vector<SheetPart>& parts, const QString& title,
                        const std::filesystem::path& path);
}
