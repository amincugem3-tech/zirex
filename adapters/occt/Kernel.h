#pragma once
#include "ports/Mechanics.h"
#include <TopoDS_Shape.hxx>
namespace zx {
struct Solid {
    TopoDS_Shape shape;
    // Available only on an original hollow spline loft and its rigid copies.
    std::shared_ptr<const Feature> passage{};
};
bool insidePassage(const Solid& duct,const Geometry& part);
// Check the closed XY polygon and return a counterclockwise copy.
std::vector<Vec> validatedProfile(std::vector<Vec> points);
Geometry measureShape(const TopoDS_Shape& s);
TopoDS_Shape sheetShape(const Feature& f);
TopoDS_Shape mechanicalShape(const Feature& f);
}
