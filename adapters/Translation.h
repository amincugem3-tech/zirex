#pragma once

#include "Assembly.h"
#include <array>
#include <cmath>
#include <stdexcept>

namespace zx {

// Offsets are always stored in the parent frame, even for anchored or moving
// mates. The columns of its world rotation are the three editable axes.
inline std::array<Vec,3> translationAxes(const Assembly& assembly, const Build& built,
                                         int index, bool world) {
    if (index < 0 || index >= int(assembly.parts.size()) || built.poses.size() != assembly.parts.size())
        throw std::runtime_error("Choose a component in the current assembly.");
    const int parent = assembly.parts[index].parent;
    if (parent < -1 || parent >= index)
        throw std::runtime_error("The component needs an earlier parent or world.");
    if (world || parent < 0) return {Vec{1,0,0}, Vec{0,1,0}, Vec{0,0,1}};
    const auto& r = built.poses[parent].rotation;
    return {Vec{r[0],r[3],r[6]}, Vec{r[1],r[4],r[7]}, Vec{r[2],r[5],r[8]}};
}

// Always evaluate a displacement from the original, unmodified assembly.
// Only the chosen offset changes. Rebuilding propagates it to dependents
// without perturbing joint travel, anchor choices or dimension bindings.
inline Component translatedComponent(const Assembly& assembly, const Build& built,
                                     int index, Vec delta, bool world) {
    const auto axes = translationAxes(assembly, built, index, false);
    if (world) {
        // A vector has no origin. For a rigid pose, R inverse is R transpose.
        const auto dot = [delta](Vec v) { return delta.x*v.x + delta.y*v.y + delta.z*v.z; };
        delta = {dot(axes[0]), dot(axes[1]), dot(axes[2])};
    }
    auto candidate = assembly.parts[index];
    auto& offset = candidate.offset;
    offset = {offset.x + delta.x, offset.y + delta.y, offset.z + delta.z};
    for (double value : {offset.x, offset.y, offset.z})
        if (!std::isfinite(value) || std::abs(value) > 1.e6)
            throw std::runtime_error("Move exceeds the parent offset limit of +/- 1000000 mm per axis.");
    return candidate;
}

} // namespace zx
