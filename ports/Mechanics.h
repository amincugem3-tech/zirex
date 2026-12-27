#pragma once
#include "core/SketchSolver.h"
#include <array>
#include <string>

namespace zx {
// Stock parts use the local Z axis. Profiles and imports keep their own origins.
// Dimensions in mm; points give an arbitrary closed XY profile without a repeated endpoint.
enum class Kind { Plate, Cylinder, Flange, Bolt, Nut, Gear, Sketch, Shaft, Lathe, Loft, Step, Sheet };
enum class CutKind { Hole, Pocket, Slot };
// Stable keys preserve dimension links across insertion and reordering.
// Local XY centre and overall size in mm. Zero depth means through all.
struct CutFeature {
    std::string key;
    CutKind kind=CutKind::Hole;
    double x=0,y=0,width=8,length=20,depth=0,angle=0;
    bool suppressed=false;
    bool operator==(const CutFeature&) const = default;
};
// Tangent-to-tangent measurements. Positive turns go from +X towards +Z.
struct Bend {
    double angle=90,radius=4,length=25;
    bool operator==(const Bend&) const = default;
};
struct BendStation {
    double start=0,center=0,end=0,allowance=0;
};
struct SheetPlan {
    double flatLength=0,midLength=0;
    std::vector<BendStation> stations;
};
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
    std::vector<CutFeature> cuts;
    // Sheet uses length for the first straight, width along Y and height for gauge.
    double kFactor=.42;
    std::vector<Bend> bends;
};
SheetPlan sheetPlan(const Feature& feature);
struct Pose {
    Vec origin;
    std::array<double,9> rotation{1,0,0,0,1,0,0,0,1}; // row major, p' = R p + origin
};
Geometry loftBody(const Feature& feature);
Geometry revolveProfile(const std::vector<Vec>& points,double degrees);
void validateCuts(const std::vector<CutFeature>& cuts);
Geometry mill(const Geometry& blank,const std::vector<CutFeature>& cuts);
Geometry makeFeature(const Feature& feature);
Geometry placed(const Geometry& g, const Pose& pose);
Geometry compound(const std::vector<const Geometry*>& parts);
struct Contact { double volume=0, distance=0; };
Contact inspectPair(const Geometry& a,const Geometry& b);
Geometry booleanResult(const Geometry& a,const Geometry& b, const std::string& operation); // cut, fuse, common
}
