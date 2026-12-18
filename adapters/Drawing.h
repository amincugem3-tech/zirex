#pragma once
#include "core/Part.h"
#include <filesystem>

namespace zx {
// Exact XY profile, millimetres. Dimensioned output is a separate SVG sheet.
void writeDrawing(const Part&, const std::filesystem::path&, bool dimensioned = false);
}
