#pragma once
#include "core/Part.h"
#include <filesystem>

namespace zx {
// Standalone OpenSCAD Customizer model. Axes and dimensions match the native part.
void writeScad(const Part&, const std::filesystem::path&);
}
