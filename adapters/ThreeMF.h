#pragma once
#include "ports/Geometry.h"

namespace zx {
void write3mf(const Geometry& geometry, const std::filesystem::path& path);
}
