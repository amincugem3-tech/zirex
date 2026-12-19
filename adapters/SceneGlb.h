#pragma once
#include "ports/Geometry.h"
#include <QString>

namespace zx {
struct SceneMesh {
    const Geometry* shape;
    QString name;
    unsigned rgb;
};
// Each input mesh is already positioned in the assembly frame in millimetres.
void writeSceneGlb(const std::vector<SceneMesh>& parts, const std::filesystem::path& path);
}
