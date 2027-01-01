#pragma once

#include "Translation.h"
#include <numbers>

namespace zx {
namespace rotation_detail {
inline constexpr double rad = std::numbers::pi / 180.;
inline double dot(Vec a, Vec b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
inline Vec difference(Vec a, Vec b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
inline Vec inFrame(const std::array<Vec,3>& axes, Vec v) {
    return {dot(axes[0],v), dot(axes[1],v), dot(axes[2],v)};
}

// Right-handed rotation about a unit vector. Computing Rv-v directly also
// retains the translation of a distant attachment under a very small turn.
inline Vec displacement(Vec v, Vec axis, double angle) {
    const double half = std::sin(angle/2);
    const double c = 2*half*half, s = std::sin(angle), along = dot(v,axis);
    return {c*(axis.x*along-v.x) + s*(axis.y*v.z-axis.z*v.y),
            c*(axis.y*along-v.y) + s*(axis.z*v.x-axis.x*v.z),
            c*(axis.z*along-v.z) + s*(axis.x*v.y-axis.y*v.x)};
}
inline Vec turn(Vec v, Vec axis, double angle) {
    const auto d = displacement(v,axis,angle);
    return {v.x+d.x, v.y+d.y, v.z+d.z};
}

// Recover the document's Rz Ry Rx convention from three rotated columns.
// At vertical pitch, set yaw to zero and absorb its contribution into roll.
// Removing yaw first keeps the roll calculation stable near this singularity.
inline Vec angles(const std::array<Vec,3>& axes) {
    const auto [x,y,z] = axes;
    const double h = std::hypot(x.x,x.y);
    const double yaw = h < 1.e-13 ? 0. : std::atan2(x.y,x.x);
    const double c = std::cos(yaw), s = std::sin(yaw);
    const double roll = std::atan2(s*z.x-c*z.y,c*y.y-s*y.x);
    return {roll/rad, std::atan2(-x.z,h)/rad, yaw/rad};
}
} // namespace rotation_detail

inline std::array<Vec,3> rotationAxes(const Assembly& assembly, const Build& built,
                                      int index, QString frame) {
    const auto basis = translationAxes(assembly,built,index,frame == "world");
    if (frame == "parent" || frame == "world") return basis;
    if (frame != "local") throw std::runtime_error("Choose world, parent or local rotation axes.");
    const auto& m = built.poses[index].rotation;
    return {Vec{m[0],m[3],m[6]},Vec{m[1],m[4],m[7]},Vec{m[2],m[5],m[8]}};
}

inline Vec rotationPivot(const Assembly& assembly, const Build& built, int index, QString pivot) {
    if (index < 0 || index >= int(assembly.parts.size()) || built.poses.size() != assembly.parts.size() ||
        built.local.size() != assembly.parts.size() || built.world.size() != assembly.parts.size() ||
        !built.local[index] || !built.world[index])
        throw std::runtime_error("Choose a built component in the current assembly.");
    const auto& part = assembly.parts[index];
    if (pivot == "center") {
        const auto& g = *built.world[index];
        return {(g.low.x+g.high.x)/2, (g.low.y+g.high.y)/2, (g.low.z+g.high.z)/2};
    }
    if (pivot == "attachment" && part.mate >= 3)
        return worldAnchor(assembly,built,index,part.source,part.sourceHole,{});
    if (pivot == "origin" || pivot == "attachment") return built.poses[index].origin;
    throw std::runtime_error("Choose the attachment, center or origin as the rotation pivot.");
}

// Every preview is measured from the original build. Editing only this
// component lets the existing mate solver carry its entire subtree with it.
inline Component rotatedComponent(const Assembly& assembly, const Build& built, int index,
                                  QString frame, QString pivot, int axis, double degrees) {
    using namespace rotation_detail;
    if (axis < 0 || axis > 2 || !std::isfinite(degrees) || std::abs(degrees) > 1.e6)
        throw std::runtime_error("Choose X, Y or Z and a finite angle within +/- 1000000 degrees.");
    const auto direction = rotationAxes(assembly,built,index,frame)[axis];
    const auto center = rotationPivot(assembly,built,index,pivot);
    const double angle = std::remainder(degrees,360.)*rad;
    if (angle == 0) return assembly.parts[index];

    // The stored offset locates the attachment in the parent frame, even
    // when the component's own origin is displaced by a non-central anchor.
    const auto attachment = rotationPivot(assembly,built,index,"attachment");
    const auto shift = displacement(difference(attachment,center),direction,angle);
    auto result = translatedComponent(assembly,built,index,shift,true);
    const auto parent = rotationAxes(assembly,built,index,"parent");
    auto orientation = rotationAxes(assembly,built,index,"local");
    for (auto& v : orientation) {
        v = inFrame(parent,turn(v,direction,angle));
        // A hinge's current travel precedes the editable Euler angles.
        // Remove that rotation without changing the joint setting or limits.
        if (result.mate == 4) {
            const Vec hinge{double(result.axis=="X"),double(result.axis=="Y"),double(result.axis=="Z")};
            v = turn(v,hinge,-result.travel*rad);
        }
    }
    result.angles = angles(orientation);
    return result;
}
} // namespace zx
