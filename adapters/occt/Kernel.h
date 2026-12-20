#pragma once
#include "ports/Mechanics.h"
#include <TopoDS_Shape.hxx>
namespace zx {
struct Solid { TopoDS_Shape shape; };
// Check the closed XY polygon and return a counterclockwise copy.
std::vector<Vec> validatedProfile(std::vector<Vec> points);
Geometry measureShape(const TopoDS_Shape& s);
TopoDS_Shape mechanicalShape(const Feature& f);
}
