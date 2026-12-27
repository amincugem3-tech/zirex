#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace zx {
// Reorder whole triangles in one opaque primitive, retaining vertex IDs and winding.
void optimizeTriangleOrder(std::vector<std::uint32_t>& indices, std::size_t vertexCount);
}
