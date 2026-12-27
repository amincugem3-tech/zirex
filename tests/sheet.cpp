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
void near(double actual,double expected) {
    if (!(std::abs(actual-expected)<=1e-6*std::max(1.,std::abs(expected))))
        throw std::runtime_error("Expected "+std::to_string(expected)+", got "+std::to_string(actual));
}
void reject(const Feature& feature) {
    try { makeFeature(feature); }
    catch (const std::runtime_error&) { return; }
    throw std::runtime_error("An invalid sheet was accepted.");
}
Feature sample() {
    Feature f;
    f.kind=Kind::Sheet;
    f.length=50;
    f.width=32;
    f.height=2;
    f.kFactor=.4;
    f.bends={{90,4,20}};
    return f;
}
Geometry verify(const Feature& f,double mid) {
    const auto g=makeFeature(f);
    near(g.solids,1);
    near(g.faces,6+4*f.bends.size()); // flat faces, cylinders and end caps
    near(g.volume,mid*f.width*f.height);
    near(g.area,2*(mid*(f.width+f.height)+f.width*f.height));
    near(g.low.y,-f.width/2);
    near(g.high.y,f.width/2);
    return g;
}
void signedTurns() {
    auto f=sample();
    auto plan=sheetPlan(f);
    const double allowance=2.4*pi;
    const double mid=70+2.5*pi;
    near(plan.flatLength,70+allowance);
    near(plan.midLength,mid);
    near(plan.stations.size(),1);
    auto s=plan.stations.front();
    near(s.start,50);
    near(s.center,50+allowance/2);
    near(s.end,50+allowance);
    near(s.allowance,allowance);

    auto up=verify(f,mid);
    near(up.low.x,0);
    near(up.high.x,56);
    near(up.low.z,-1);
    near(up.high.z,25);
    f.bends.front().angle=-90;
    auto down=verify(f,mid);
    near(down.low.z,-25);
    near(down.high.z,1);
    near(sheetPlan(f).flatLength,plan.flatLength);
    f.kFactor=.5;
    near(sheetPlan(f).flatLength,mid);
    f.kFactor=0;
    near(sheetPlan(f).flatLength,70+2*pi);
    verify(f,mid); // The neutral axis changes the blank, not the folded dimensions.
}
void mixedRadii() {
    auto f=sample();
    f.bends.push_back({-45.5,2,10});
    f.bends.push_back({-44.5,7,15});
    auto plan=sheetPlan(f);
    const double b1=2.4*pi,b2=45.5*pi/180*2.8,b3=44.5*pi/180*7.8;
    near(plan.stations.size(),3);
    near(plan.stations[1].center,70+b1+b2/2);
    near(plan.stations[2].start,80+b1+b2);
    near(plan.stations[2].end,80+b1+b2+b3);
    near(plan.flatLength,95+b1+b2+b3);
    const double mid=95+2.5*pi+(45.5*3+44.5*8)*pi/180;
    near(plan.midLength,mid);
    auto g=verify(f,mid);
    struct Temp {
        std::filesystem::path path=std::filesystem::temp_directory_path()/
            ("zerix-sheet-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".step");
        ~Temp(){std::error_code ec;std::filesystem::remove(path,ec);}
    } file;
    writeStep(g,file.path);
    auto copy=readStep(file.path);
    near(copy.solids,1);
    near(copy.volume,g.volume);
    near(copy.area,g.area);
    near(copy.high.x,g.high.x);
    near(copy.high.z,g.high.z);
}
void clearance() {
    auto f=sample();
    f.bends.push_back({90,4,20});
    f.bends.push_back({90,4,24}); // end cap just touches the first straight
    reject(f);
    f.bends.back().length=28;
    reject(f);
    f.bends.back().length=23.999;
    verify(f,90+23.999+7.5*pi);
    f.bends.back().length=20;
    f.bends.push_back({90,4,10}); // arc passes through the first straight
    reject(f);
}
void limits() {
    auto f=sample();
    f.height=f.width=f.length=.1;
    f.bends={{1,.1,.1}};
    verify(f,.2+.15*pi/180);
    f=sample();
    f.bends={{-175,4,20}};
    verify(f,70+175*pi/180*5);
    f.bends.clear();
    reject(f);
    for (int i=0;i<6;++i) {
        f.bends.push_back({30,2,10});
        f.bends.push_back({-30,2,10});
    }
    verify(f,170+6*pi);
    f.bends.push_back({90,4,20});
    reject(f);
    f.bends.pop_back();
    for (auto& b:f.bends) b.length=10000;
    reject(f);
    f=sample();
    f.cuts.emplace_back();
    reject(f);
    const double nan=std::numeric_limits<double>::quiet_NaN(),inf=std::numeric_limits<double>::infinity();
    for (double bad:{nan,inf,0.,.099,10001.}) {
        f=sample(); f.length=bad; reject(f);
        f=sample(); f.width=bad; reject(f);
        f=sample(); f.bends.front().length=bad; reject(f);
    }
    for (double bad:{nan,inf,.099,1001.}) { f=sample(); f.bends.front().radius=bad; reject(f); }
    for (double bad:{nan,inf,.099,100.1}) { f=sample(); f.height=bad; reject(f); }
    for (double bad:{nan,inf,-.001,.501}) { f=sample(); f.kFactor=bad; reject(f); }
    for (double bad:{nan,inf,-176.,-.99,0.,.99,176.}) { f=sample(); f.bends.front().angle=bad; reject(f); }
}
}
int main() {
    try { signedTurns(); mixedRadii(); clearance(); limits(); }
    catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Sheet development and folded solid checks passed\n";
}
