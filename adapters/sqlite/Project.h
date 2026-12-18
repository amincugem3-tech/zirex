#pragma once
#include "core/Document.h"
#include <filesystem>

namespace zx {
void saveProject(const std::filesystem::path&, const Document&);
Document loadProject(const std::filesystem::path&);
}
