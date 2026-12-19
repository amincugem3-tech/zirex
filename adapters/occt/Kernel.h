#pragma once
#include "ports/Mechanics.h"
#include <TopoDS_Shape.hxx>
namespace zx {
struct Solid { TopoDS_Shape shape; };
Geometry measureShape(const TopoDS_Shape& s);
TopoDS_Shape mechanicalShape(const Feature& f);
}
