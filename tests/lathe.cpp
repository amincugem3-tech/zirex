#include "ports/Mechanics.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace zx;
namespace {
constexpr double pi=std::numbers::pi_v<double>;
using Profile=std::vector<Vec>;

void near(double actual,double expected) {
    if (!(std::abs(actual-expected)<=1e-6*std::max(1.,std::abs(expected))))
        throw std::runtime_error("Expected "+std::to_string(expected)+", got "+std::to_string(actual));
}
void reject(const Profile& points,double angle=360) {
    try { revolveProfile(points,angle); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("An invalid profile or sweep was accepted.");
}

void roundStock() {
    const Profile shaft{{0,-5},{4,-5},{4,5},{0,5}};
    const Profile bushing{{5,-5},{10,-5},{10,5},{5,5}};
    auto outer=revolveProfile(bushing,360);
    auto inner=revolveProfile(shaft,360);
    near(outer.volume,750*pi);
    near(inner.volume,160*pi);
    near(inner.low.z,-5);
    near(inner.high.z,5);
    near(inspectPair(inner,outer).distance,1);
    near(inspectPair(outer,inner).distance,1);
    auto quarter=revolveProfile(bushing,90);
    near(quarter.volume,750*pi/4);
    near(quarter.low.x,0);
    near(quarter.low.y,0);
    near(quarter.high.x,10);
    near(quarter.high.y,10);
    near(quarter.area,2*50+pi*(2*75+2*15*10)/4);
    near(revolveProfile(shaft,1).volume,160*pi/360);
}

void meridian() {
    // A flanged bushing, a stepped shoulder and a through bore.
    Feature f;
    f.kind=Kind::Lathe;
    f.points={{5,0},{15,0},{15,4},{10,4},{10,12},{5,12}};
    const auto full=makeFeature(f);
    near(full.volume,1400*pi);
    near(full.solids,1);
    std::reverse(f.points.begin(),f.points.end());
    f.sweep=270;
    auto partial=makeFeature(f);
    near(partial.volume,1050*pi);
    near(partial.faces,full.faces+2);
    near(partial.high.z,12);
    near(partial.area,full.area*.75+2*(10*4+5*8));

    struct Temp {
        std::filesystem::path path=std::filesystem::temp_directory_path()/
            ("zerix-lathe-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".step");
        ~Temp(){std::error_code ec;std::filesystem::remove(path,ec);}
    } file;
    writeStep(partial,file.path);
    auto copy=readStep(file.path);
    near(copy.volume,partial.volume);
    near(copy.solids,1);
    near(copy.area,partial.area);

    // Non-rectangular sections on the axis. The first is a cone.
    near(revolveProfile({{0,0},{8,0},{0,12}},360).volume,256*pi);
    auto stepped=revolveProfile({{0,-2},{6,-2},{6,0},{3,0},{3,10},{0,10}},180);
    near(stepped.volume,81*pi);
    near(stepped.low.z,-2);
    near(stepped.high.z,10);
    near(stepped.low.y,0);
    near(stepped.high.y,6);
    // Truncated cone with a cylindrical bore. Fractional angles are preserved.
    const Profile taper{{2,0},{9,0},{6,8},{2,8}};
    near(revolveProfile(taper,127.5).volume,8*pi*((81+54+36)/3-4)*127.5/360);
}

void invalid() {
    const double inf=std::numeric_limits<double>::infinity();
    const double nan=std::numeric_limits<double>::quiet_NaN();
    const Profile valid{{0,0},{10,0},{0,5}};
    for (double angle:{0.,.999,361.,inf,nan}) reject(valid,angle);
    reject({});
    reject({{5,0},{5,10}});
    reject({{0,0},{5,10},{0,10},{5,0}});
    reject({{0,0},{5,0},{5,10},{1,0}});
    reject({{0,0},{5,0},{0,10},{0,0}});
    reject({{-1,0},{10,0},{0,10}});
    reject({{0,0},{10001,0},{0,10}});
    reject({{0,0},{10,0},{0,-10001}});
    reject({{0,0},{10,0},{0,nan}});
    reject({{0,0},{inf,0},{0,10}});
    reject({{0,0},{10,0},{0,10,1}});
    reject({{0,0},{10,0},{0,.001}});
    reject({{0,0},{10,-5},{10,5}}); // single point on axis
    reject({{.00001,0},{10,-5},{10,5}});
}
}
int main() {
    try { roundStock(); meridian(); invalid(); }
    catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Lathe profile checks passed\n";
}
