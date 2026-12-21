#pragma once
#include "core/SketchSolver.h"
#include <array>
#include <string>

namespace zx {
// Stock parts use the local Z axis. Profiles and imports keep their own origins.
// Dimensions in mm; points give an arbitrary closed XY profile without a repeated endpoint.
enum class Kind { Plate, Cylinder, Flange, Bolt, Nut, Gear, Sketch, Shaft, Lathe, Loft, Step };
struct Feature {
    Kind kind = Kind::Plate;
    double length=80, width=50, height=10, fillet=0; // length=outside diameter for round stock
    double bore=0, diameter=8, pitch=20;  // pitch = linear spacing or bolt circle diameter
    int count=0; // through holes in plate/flange; gear tooth count
    int webHoles=0;
    double hub=35, rise=10; // hub or head diameter (across flats for hex) and extra height
    double module=2; // spur gear module
    std::vector<Vec> points;
    double sweep=360; // degrees of revolution around the local Z axis
    std::vector<Constraint> constraints;
    double midX=53,midY=37,endX=46,endY=30;
    double shiftX=15,shiftY=7,wall=3,twist=35;

};
struct Pose {
    Vec origin;
    std::array<double,9> rotation{1,0,0,0,1,0,0,0,1}; // row major, p' = R p + origin
};
Geometry loftBody(const Feature& feature);
Geometry revolveProfile(const std::vector<Vec>& points,double degrees);
Geometry makeFeature(const Feature& feature);
Geometry placed(const Geometry& g, const Pose& pose);
Geometry compound(const std::vector<const Geometry*>& parts);
struct Contact { double volume=0, distance=0; };
Contact inspectPair(const Geometry& a,const Geometry& b);
Geometry booleanResult(const Geometry& a,const Geometry& b, const std::string& operation); // cut, fuse, common
}
