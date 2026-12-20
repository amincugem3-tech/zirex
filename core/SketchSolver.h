#pragma once
#include "ports/Geometry.h"

namespace zx {
enum class Rule { Horizontal, Vertical, FixX, FixY, DeltaX, DeltaY, Length };

// Vertex indices start at zero. FixX/FixY use a == b. Deltas are B minus A.
// Horizontal/Vertical use value = 0. Length is the positive XY distance in mm.
struct Constraint {
    Rule rule;
    int a, b;
    double value = 0;
    bool operator==(const Constraint&) const = default;
};

struct SolvedSketch {
    std::vector<Vec> points;
    int dof;        // 2N minus local constraint Jacobian rank
    int redundant;  // rule count minus that rank, including singular alignments
};

// Solve up to 512 constraints on up to 256 points. Open, incomplete drafts
// are allowed. Validate the closed polygon separately before extrusion.
// Throws std::runtime_error for invalid input, conflicts or non-convergence.
SolvedSketch solveSketch(const std::vector<Vec>& points, const std::vector<Constraint>& rules);
}
