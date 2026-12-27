#include "adapters/MeshOptimization.h"
#include <algorithm>
#include <array>
#include <deque>
#include <iostream>
#include <random>
#include <stdexcept>

namespace {
using Index = std::uint32_t;
using List = std::vector<Index>;
using Triangle = std::array<Index, 3>;

void check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

// Independent, literal 16-entry FIFO simulation.
std::size_t countMisses(const List& indices) {
    std::deque<Index> cache;
    std::size_t total = 0;
    for (auto v : indices) {
        if (std::find(cache.begin(), cache.end(), v) != cache.end()) continue;
        if (cache.size() == 16) cache.pop_front();
        cache.push_back(v);
        ++total;
    }
    return total;
}

std::vector<Triangle> triangles(const List& indices) {
    std::vector<Triangle> result;
    for (std::size_t i = 0; i < indices.size(); i += 3)
        result.push_back({indices[i], indices[i+1], indices[i+2]});
    std::sort(result.begin(), result.end());
    return result;
}

void scrambledGrid() {
    constexpr Index side = 48;
    std::vector<Triangle> cells;
    for (Index y = 0; y + 1 < side; ++y)
        for (Index x = 0; x + 1 < side; ++x) {
            Index a = y * side + x;
            cells.push_back({a, a+1, a+side});
            cells.push_back({a+side, a+1, a+side+1});
        }
    cells.push_back(cells.front()); // duplicates must retain multiplicity
    cells.push_back({0, side, 1}); // opposite winding
    std::shuffle(cells.begin(), cells.end(), std::mt19937{174});
    List original;
    for (auto& tri : cells) original.insert(original.end(), tri.begin(), tri.end());
    auto reordered = original;
    zx::optimizeTriangleOrder(reordered, side*side);
    check(triangles(original) == triangles(reordered), "The oriented triangle multiset changed.");
    const auto oldCost = countMisses(original), newCost = countMisses(reordered);
    check(newCost < oldCost / 2, "Poor vertex reuse on the scrambled grid.");
    std::cout << "16-entry FIFO misses on scrambled grid: " << oldCost << " -> " << newCost << '\n';
    zx::optimizeTriangleOrder(reordered, side*side);
    check(countMisses(reordered) <= newCost, "A second pass regressed cache reuse.");
}

void edgeCases() {
    List empty;
    zx::optimizeTriangleOrder(empty, 0);
    List ordered;
    for (Index i = 0; i < 18; ++i) ordered.insert(ordered.end(), {i, i+1, i+2});
    const auto before = ordered;
    zx::optimizeTriangleOrder(ordered, 20);
    check(ordered == before, "Already optimal order changed.");
    for (auto bad : {List{0,1}, List{0,1,7}}) {
        const auto snapshot = bad;
        try {
            zx::optimizeTriangleOrder(bad, 3);
            throw std::runtime_error("Invalid indices accepted.");
        } catch (const std::invalid_argument&) {
            check(bad == snapshot, "Validation failure changed input.");
        }
    }
}
}

int main() {
    try {
        edgeCases();
        scrambledGrid();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
