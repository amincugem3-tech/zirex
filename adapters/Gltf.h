#pragma once
#include "ports/Geometry.h"

namespace zx {
// Exports the display tessellation, converting millimetres/Z up to metres/Y up.
void writeGlb(const Geometry& geometry, const std::filesystem::path& path, unsigned rgb=0x5C84A6);
}
