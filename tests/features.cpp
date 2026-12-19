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
double disk(double d) { return pi*d*d/4; }
void near(double value,double expected,double rel=1e-7) {
    if (!(std::abs(value-expected)<=rel*std::max(1.,std::abs(expected))))
        throw std::runtime_error("Expected "+std::to_string(expected)+", got "+std::to_string(value));
}
void reject(const Feature& f) {
    try { makeFeature(f); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("An invalid feature was accepted.");
}

// Area between ideal involute flanks by integrating sector angle over radius.
// At radii below the base circle the radial segments keep that angle constant.
double gearArea(const Feature& f) {
    const double alpha=pi/9, pitch=f.module*f.count/2, base=pitch*std::cos(alpha);
    const double root=pitch-1.25*f.module, tip=pitch+f.module;
    const auto t=[&](double r) {return std::sqrt(std::max(0.,r*r/(base*base)-1));};
    const auto halfWidth=[&](double r) {
        return pi/(2*f.count)+std::tan(alpha)-alpha-(t(r)-std::atan(t(r)));
    };
    const double tooth=halfWidth(tip)*tip*tip-halfWidth(root)*root*root+
                       base*base*(std::pow(t(tip),3)-std::pow(t(root),3))/3;
    return pi*root*root+f.count*tooth-disk(f.bore);
}

struct Scratch {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("zirex-gears-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".step");
    ~Scratch() { std::error_code ec; std::filesystem::remove(path,ec); }
};

void parts() {
    Feature f;
    f.fillet=6; f.count=3; f.diameter=9; f.pitch=21;
    auto plate=makeFeature(f);
    near(plate.low.x,-40); near(plate.high.y,25); near(plate.low.z,0);
    near(plate.volume,(80*50-(4-pi)*36-3*disk(9))*10);

    f.kind=Kind::Cylinder;
    f.bore=14;
    near(makeFeature(f).volume,(disk(80)-disk(14))*10);
    f.bore=80; reject(f);

    f.kind=Kind::Flange; f.count=6; f.bore=12; f.hub=32;
    f.pitch=52; f.diameter=8; f.rise=7;
    const double blank=(disk(80)-disk(12))*10;
    auto g=makeFeature(f);
    near(g.volume,blank+7*(disk(32)-disk(12))-6*disk(8)*10);
    near(g.high.z,17); near(g.low.x,-40);
    f.pitch=39; reject(f);
    f.pitch=72; reject(f);
    f.pitch=52; f.count=24; reject(f);
    f.count=0; f.rise=0;
    near(makeFeature(f).volume,blank);

    f.kind=Kind::Shaft; f.rise=12; f.hub=96;
    near(makeFeature(f).volume,blank+12*(disk(96)-disk(12)));
    f.hub=20;
    near(makeFeature(f).volume,blank+12*(disk(20)-disk(12)));
    f.hub=12; reject(f);

    f.kind=Kind::Bolt; f.length=8; f.hub=13; f.rise=5;
    const double hex=std::sqrt(3.)*13*13/2;
    g=makeFeature(f);
    near(g.volume,disk(8)*10+hex*5);
    near(g.high.z,15); near(g.high.y,6.5);
    f.hub=7; reject(f);

    f.kind=Kind::Nut; f.length=13; f.bore=8;
    near(makeFeature(f).volume,(hex-disk(8))*10);
    f.bore=0; reject(f);
}

void gearing() {
    Feature f;
    f.kind=Kind::Gear; f.module=2; f.bore=8; f.pitch=0;
    for (int n:{12,24,41,42,96}) {
        f.count=n;
        auto g=makeFeature(f);
        near(g.solids,1);
        near(g.high.x,(n+2)*f.module/2);
        near(g.volume,gearArea(f)*f.height,2e-6);
        if (n==12) {
            Scratch temp;
            writeStep(g,temp.path);
            auto copy=readStep(temp.path);
            near(copy.solids,1);
            near(copy.volume,g.volume,1e-6);
        }
    }
    f.count=30; f.module=2.25; f.bore=14.2; f.pitch=42; f.diameter=10; f.webHoles=6;
    near(makeFeature(f).volume,(gearArea(f)-6*disk(10))*f.height,2e-6);
    f.pitch=55; reject(f);
    f.pitch=23; reject(f);
    f.pitch=42; f.webHoles=20; reject(f);
    f.webHoles=0; f.module=2;
    f.count=11; reject(f);
    f.count=97; reject(f);
    f.count=24; f.bore=44; reject(f);
    f.bore=4; f.module=std::numeric_limits<double>::quiet_NaN(); reject(f);
}

void profiles() {
    Feature f;
    f.kind=Kind::Sketch;
    f.points={{1,1},{11,1},{11,5},{5,5},{5,11},{1,11}};
    auto shape=makeFeature(f);
    near(shape.volume,640);
    near(shape.low.x,1); near(shape.high.y,11);
    std::reverse(f.points.begin(),f.points.end());
    near(makeFeature(f).volume,640);
    f.points.push_back(f.points.front()); reject(f);
    f.points={{0,0},{10,8},{0,8},{10,0}}; reject(f);
    f.points={{0,0},{10,0},{5,0},{8,10}}; reject(f);
    f.points={{0,0},{10,0},{5,10,1}}; reject(f);
    f.points={{0,0},{10,0},{0,0.001}}; reject(f);
    f.points={{0,0},{10,0},{5,10}}; f.height=0; reject(f);
}
}
int main() {
    try { parts(); gearing(); profiles(); }
    catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
    std::cout<<"Mechanical feature checks passed\n";
}
