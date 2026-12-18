#pragma once
#include "core/Part.h"
#include <vector>
#include <filesystem>
#include <memory>
namespace zx {
struct Vec { double x=0, y=0, z=0; };
struct Triangle { Vec a,b,c; Vec normal; int face=0; };
struct Solid;
struct Geometry {
    std::shared_ptr<Solid> solid;
    std::vector<Triangle> triangles;
    std::vector<std::vector<Vec>> edges;
    double volume=0, area=0;
    int faces=0, solids=0;
    bool valid=false;
    Vec low,high;
};
// Throw std::runtime_error with user-readable English on failure.
Geometry build(const Part& p);
Geometry readStep(const std::filesystem::path& path);
void writeStep(const Geometry& g,const std::filesystem::path& path);
void writeStl(const Geometry& g,const std::filesystem::path& path);
}
