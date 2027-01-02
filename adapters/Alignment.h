#pragma once

#include "Translation.h"
#include <numeric>

namespace zx {

// Each enabled axis refers to world bounding planes of the two selected
// solids. Descendants follow the translation but never enlarge either box.
struct AlignmentAxis {
    int source = -1, target = -1; // -1 off, 0 min, 1 center, 2 max
    double gap = 0;               // signed source minus target, mm
};
using Alignment = std::array<AlignmentAxis,3>;

inline bool alignmentTarget(const Assembly& doc, int index, int target) {
    const int count = int(doc.parts.size());
    if (index < 0 || index >= count || target < 0 || target >= count) return false;
    // The assembly solver requires earlier parents. Check that invariant
    // while walking so a malformed chain cannot loop or escape the array.
    while (target != -1) {
        if (target == index) return false;
        const int parent = doc.parts[target].parent;
        if (parent < -1 || parent >= target) return false;
        target = parent;
    }
    return true;
}

inline double alignmentPlane(const Geometry& body, int axis, int selector) {
    if (axis < 0 || axis > 2 || selector < 0 || selector > 2)
        throw std::runtime_error("Choose a min, center or max plane on X, Y or Z.");
    const double lo = std::array{body.low.x,body.low.y,body.low.z}[axis];
    const double hi = std::array{body.high.x,body.high.y,body.high.z}[axis];
    if (!std::isfinite(lo) || !std::isfinite(hi) || lo > hi)
        throw std::runtime_error("Invalid component bounds.");
    return selector == 0 ? lo : selector == 1 ? std::midpoint(lo,hi) : hi;
}

inline Vec alignmentDelta(const Assembly& doc, const Build& built, int index, int target,
                          const Alignment& axes) {
    if (!alignmentTarget(doc,index,target))
        throw std::runtime_error("Choose another reference outside the moving component's descendants.");
    if (built.world.size() != doc.parts.size() || !built.world[index] || !built.world[target])
        throw std::runtime_error("Choose two built components in this assembly.");
    std::array<double,3> delta{};
    bool enabled = false;
    for (int i=0; i<3; ++i) {
        const auto& rule = axes[i];
        if (rule.source == -1 && rule.target == -1) continue;
        enabled = true;
        if (!std::isfinite(rule.gap) || std::abs(rule.gap) > 1.e6)
            throw std::runtime_error("Choose a finite alignment gap within +/- 1000000 mm.");
        const double from = alignmentPlane(*built.world[index],i,rule.source);
        const double to = alignmentPlane(*built.world[target],i,rule.target);
        const double shift = (to-from) + rule.gap;
        if (!std::isfinite(shift)) throw std::runtime_error("Invalid alignment displacement.");
        // Re-aligning a rebuilt oblique solid should not create a new edit
        // for floating-point residue in the computed world bounds.
        if (std::abs(shift) > 1.e-9) delta[i] = shift;
    }
    if (!enabled) throw std::runtime_error("Enable at least one alignment axis.");
    return {delta[0],delta[1],delta[2]};
}

inline Component alignedComponent(const Assembly& doc, const Build& built, int index, int target,
                                  const Alignment& axes) {
    return translatedComponent(doc,built,index,alignmentDelta(doc,built,index,target,axes),true);
}

} // namespace zx
