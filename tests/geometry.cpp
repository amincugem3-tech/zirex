#include "ports/Geometry.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace zx;

namespace {

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void near(double actual, double expected, double tolerance = 1e-7) {
    if (!(std::abs(actual - expected) <= tolerance * std::max(1., std::abs(expected))))
        throw std::runtime_error("Expected " + std::to_string(expected) +
                                 ", got " + std::to_string(actual));
}

template <class F>
void rejects(F fn) {
    try {
        fn();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("Invalid geometry or IO was accepted");
}

void single(const Geometry& g, double volume, double area) {
    check(g.valid && g.solids == 1 && g.solid, "Expected one valid solid");
    near(g.volume, volume);
    near(g.area, area);
    check(!g.triangles.empty() && !g.edges.empty(), "Missing display mesh");
    double signedVolume = 0;
    for (const auto& t : g.triangles) {
        const auto [x,y,z] = t.normal;
        near(x*x + y*y + z*z, 1);
        check(t.face >= 1 && t.face <= g.faces, "Invalid face reference");
        const auto [u,v,w] = t.a;
        const double a = t.b.x-u, b = t.b.y-v, c = t.b.z-w;
        const double d = t.c.x-u, e = t.c.y-v, f = t.c.z-w;
        const double nx = b*f - c*e, ny = c*d - a*f, nz = a*e - b*d;
        check(nx*x + ny*y + nz*z > 0, "Incorrect triangle winding");
        signedVolume += (u*nx + v*ny + w*nz)/6;
    }
    // A mesh is allowed a looser approximation than the B-rep.
    near(signedVolume, volume, .005);
}

struct Scratch {
    fs::path dir = fs::temp_directory_path() /
        ("zirex-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch() { check(fs::create_directory(dir), "Could not create fixture directory"); }
    ~Scratch() { std::error_code ec; fs::remove_all(dir, ec); }
};

void testGeometry() {
    constexpr double pi = std::numbers::pi;
    Part p;
    const auto box = build(p);
    single(box, 40000, 10600);
    check(box.faces==6 && box.edges.size()==12, "Plate topology");
    near(box.low.x,0); near(box.low.y,0); near(box.low.z,0);
    near(box.high.x,80); near(box.high.y,50); near(box.high.z,10);
    p.thickness = 12;
    single(build(p), 48000, 11120);

    p.diameter = 10;
    p.holes = 1;
    auto drilled = build(p);
    near(drilled.volume, 47057.52220, 1e-6);
    p.thickness = 10;
    drilled = build(p);
    near(drilled.volume, 39214.60184, 1e-6);

    p.holes = 3;
    p.fillet = 5;
    const double area = 4000 - (4-pi)*25 - 3*pi*25;
    const double perimeter = 260 - 40 + 10*pi + 3*10*pi;
    const auto plate = build(p);
    single(plate, area*10, 2*area + perimeter*10);
    check(plate.faces==13, "Three cylindrical bores and four rounded corners");
    p.profile = Part::Profile::Cylinder;
    rejects([&]{ build(p); });
    p.fillet = 0;
    rejects([&]{ build(p); });
    p.holes = 1;
    single(build(p), pi*(1600-25)*10, 2*pi*(1600-25) + pi*90*10);
    p.holes = 0;
    single(build(p), pi*16000, pi*4000);

    rejects([]{ build({.thickness=0}); });
    rejects([]{ build({.length=std::numeric_limits<double>::quiet_NaN()}); });
    rejects([]{ build({.width=1e6}); });
    rejects([]{ build({.holes=65}); });
    rejects([]{ build({.holes=-1}); });
    rejects([]{ build({.fillet=25}); });
    rejects([]{ build({.fillet=.001}); });
    rejects([]{ build({.holes=2, .diameter=10, .pitch=10}); });
    rejects([]{ build({.holes=2, .diameter=10, .pitch=70}); });
    rejects([]{ build({.holes=1, .diameter=50}); });

    Scratch files;
    const auto step = files.dir / u8"plate-\u06cc.step";
    const auto stl = files.dir / "plate.stl";
    writeStep(box, step);
    auto read = readStep(step);
    single(read, 40000, 10600);
    check(read.faces == 6, "STEP box topology");
    // Export again to exercise replacement and curved STEP geometry.
    writeStep(plate, step);
    read = readStep(step);
    single(read, area*10, 2*area + perimeter*10);
    writeStl(read, stl);
    check(fs::file_size(stl) == 84 + 50 * read.triangles.size(), "Binary STL size");
    rejects([&]{ readStep(files.dir / "missing.step"); });
    rejects([&]{ writeStep({}, step); });
    rejects([&]{ writeStl({}, stl); });
    single(readStep(step), area*10, 2*area + perimeter*10);
    std::ofstream(step) << "Not a STEP document.";
    rejects([&]{ readStep(step); });
}

} // namespace

int main() {
    try {
        testGeometry();
        std::cout << "OCCT geometry checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Geometry test failed: " << e.what() << '\n';
        return 1;
    }
}
