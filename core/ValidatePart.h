#pragma once
#include "core/Part.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
// Shared by command validation, the geometry boundary and the project reader.
// All active and dormant field values are stored in millimetres.
inline void validatePart(const Part& p) {
    constexpr double gap = 0.0001;
    auto length = [](double mm) { return std::isfinite(mm) && mm >= 0.1 && mm <= 10000; };
    if (p.profile != Part::Profile::Plate && p.profile != Part::Profile::Cylinder)
        throw std::runtime_error("Unknown sketch profile.");
    if (!length(p.length) || !length(p.width) || !length(p.thickness))
        throw std::runtime_error("Part dimensions must be between 0.1 and 10000 mm.");
    if (!length(p.diameter) || !length(p.pitch))
        throw std::runtime_error("Diameter and pitch must be between 0.1 and 10000 mm.");
    if (p.holes < 0 || p.holes > 64)
        throw std::runtime_error("Choose between 0 and 64 holes.");
    if (p.profile == Part::Profile::Cylinder && (p.holes > 1 || p.fillet != 0))
        throw std::runtime_error("A cylinder supports one central bore and no corner fillets.");
    if (p.fillet != 0 && !(p.fillet >= 0.01 && 2*p.fillet + gap < std::min(p.length,p.width)))
        throw std::runtime_error("Use radius 0 or at least 0.01 mm, below half the smaller side.");
    if (p.holes > 1 && p.pitch <= p.diameter + gap)
        throw std::runtime_error("Holes would touch. Increase pitch or reduce diameter.");
    if (p.holes > 0 && ((p.holes-1)*p.pitch + p.diameter + 2*gap >= p.length ||
                     (p.profile == Part::Profile::Plate && p.diameter + 2*gap >= p.width)))
        throw std::runtime_error("Hole pattern reaches the outer wall. Reduce count, pitch or diameter.");
}
} // namespace zx
