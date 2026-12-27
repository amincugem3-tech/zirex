#include "MeshOptimization.h"
#include "vendor/meshoptimizer/meshoptimizer.h"
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace zx {
namespace {
constexpr std::uint32_t cacheSize = 16;

// A FIFO post-transform cache is a deterministic proxy for vertex reuse.
// Advance the timestamp only on insertion, so hits do not refresh an entry.
std::uint32_t misses(const std::vector<std::uint32_t>& indices, std::size_t vertexCount) {
    std::vector<std::uint32_t> inserted(vertexCount, 0);
    std::uint32_t next = cacheSize + 1;
    for (auto v : indices)
        if (next - inserted[v] > cacheSize)
            inserted[v] = next++;
    return next - (cacheSize + 1);
}
}

void optimizeTriangleOrder(std::vector<std::uint32_t>& indices, std::size_t vertexCount) {
    constexpr auto maxIndex = std::numeric_limits<std::uint32_t>::max();
    if (indices.size() % 3 || indices.size() > maxIndex - cacheSize - 1 ||
        vertexCount > maxIndex ||
        std::any_of(indices.begin(), indices.end(), [vertexCount](auto v){return v >= vertexCount;}))
        throw std::invalid_argument("Invalid GLB triangle indices.");
    if (indices.empty() || vertexCount <= cacheSize) return;

    const auto original = misses(indices, vertexCount);
    // The local exporter builds a dense list of referenced vertices per mesh.
    if (original <= vertexCount) return;
    std::vector<std::uint32_t> candidate(indices.size());
    meshopt_optimizeVertexCache(candidate.data(), indices.data(), indices.size(), vertexCount);
    if (misses(candidate, vertexCount) < original) indices.swap(candidate);
}
}
