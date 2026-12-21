#pragma once
#include "adapters/SceneGlb.h"

namespace zx {
void writeScene3mf(const std::vector<SceneMesh>& parts, const std::filesystem::path& path);
void write3mf(const Geometry& geometry, const std::filesystem::path& path);
}
