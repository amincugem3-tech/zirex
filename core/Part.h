#pragma once
#include <string>
namespace zx {
struct Part {
    // All lengths in mm. Plate anchored at (0,0,0). Cylinder diameter = length.
    enum class Profile { Plate, Cylinder };
    Profile profile = Profile::Plate;
    double length = 80, width = 50, thickness = 10;
    double fillet = 0; // radius on four vertical plate edges
    int holes = 0; // through pockets along X, centred on Y=width/2
    double diameter = 8, pitch = 20; // array centred on part
    bool operator==(const Part&) const = default;
};
}
