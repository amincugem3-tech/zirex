#include "ports/Mechanics.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace {
using namespace zx;
constexpr double pi=std::numbers::pi_v<double>;
void near(double actual,double expected,double tolerance=2.e-6) {
    if(!(std::abs(actual-expected)<=tolerance*std::max(1.,std::abs(expected))))
        throw std::runtime_error("Loft expected "+std::to_string(expected)+", got "+std::to_string(actual));
}
void reject(const Feature& f) {
    try {loftBody(f);}
    catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid loft was accepted.");
}

Feature cylinder() {
    Feature f;f.kind=Kind::Loft;
    f.length=f.midX=f.endX=20;
    f.width=f.midY=f.endY=20;
    f.twist=f.shiftX=f.shiftY=f.wall=0;
    f.height=30;
    return f;
}
void straight() {
    auto f=cylinder();
    auto solid=loftBody(f);
    near(solid.volume,3000*pi);
    near(solid.area,800*pi);
    near(solid.low.x,-10);
    near(solid.high.z,30);
    near(solid.faces,3);
    f.wall=2;
    auto tube=loftBody(f);
    near(tube.volume,36*30*pi);
    near(tube.area,(72+36*30)*pi);
    near(tube.faces,4);
    // A pin inside the tube must have a gap, not a shared volume.
    const auto shaft=revolveProfile({{0,0},{6,0},{6,30},{0,30}},360);
    const auto gap=inspectPair(shaft,tube);
    near(gap.volume,0);
    near(gap.distance,2);
}
void sectionInterpolation() {
    auto f=cylinder();
    f.midX=f.midY=30;
    f.endX=f.endY=40;
    near(loftBody(f).volume,pi*30*(100+200+400)/3);
    // For a fixed minor radius and quadratic major radius, Simpson's rule
    // gives the exact volume from the three specified section areas.
    f.midX=36;f.midY=f.endY=20;f.endX=24;
    const auto expected=pi*10*30*(10+4*18+12)/6;
    near(loftBody(f).volume,expected);
    f.shiftX=25;f.shiftY=-11;
    auto skewed=loftBody(f);
    near(skewed.volume,expected);
    near(skewed.low.y,-21);
    near(skewed.high.y,10);
    f.wall=3;
    near(loftBody(f).volume,expected-pi*7*30*(7+4*15+9)/6);
}
void twisted() {
    Feature f;f.kind=Kind::Loft;
    f.length=74;f.width=62;f.height=68;
    f.midX=53;f.midY=37;f.endX=46;f.endY=30;
    f.shiftX=15;f.shiftY=7;f.twist=35;f.wall=3;
    auto g=loftBody(f);
    near(g.solids,1);
    near(g.faces,4);
    near(g.low.z,0);
    near(g.high.z,f.height);
    near(g.volume,28648.7,1.e-5);
    // A pin passes through the lower end of this asymmetric bore.
    const auto peg=revolveProfile({{0,0},{6,0},{6,12},{0,12}},360);
    const auto opening=inspectPair(peg,g);
    near(opening.volume,0);
    near(opening.distance,13.84513178);
    const Pose turned{{52,17,-90},{0,0,1,1,0,0,0,1,0}};
    near(inspectPair(placed(g,turned),placed(peg,turned)).distance,opening.distance);
    near(booleanResult(g,peg,"cut").volume,g.volume);
    near(booleanResult(peg,g,"fuse").volume,g.volume+peg.volume);
    bool empty=false;
    try{booleanResult(g,peg,"common");}catch(const std::runtime_error&){empty=true;}
    if(!empty)throw std::runtime_error("Unexpected volume inside a passage.");
    f.twist=-35;f.shiftY=-7;
    const auto mirror=loftBody(f);
    near(mirror.volume,g.volume);near(mirror.area,g.area);
    // Verify that the passage survives a fresh STEP translation.
    struct Temp {
        std::filesystem::path path=std::filesystem::temp_directory_path()/
            ("zerix-loft-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".step");
        ~Temp(){std::error_code ec;std::filesystem::remove(path,ec);}
    } file;
    writeStep(g,file.path);
    auto copy=readStep(file.path);
    near(copy.volume,g.volume);near(copy.area,g.area);near(copy.solids,1);
}
void embeddedPin() {
    // Disjoint boundaries do not mean disjoint solids. This pin sits
    // completely inside the wall of an elliptical tube.
    auto f=cylinder();
    f.length=f.midX=f.endX=30;
    f.wall=3;
    auto tube=loftBody(f);
    auto pin=revolveProfile({{0,0},{.5,0},{.5,4},{0,4}},360);
    auto embedded=placed(pin,{{13.5,0,5}});
    auto contact=inspectPair(tube,embedded);
    near(contact.volume,pi);
    near(contact.distance,0);
}
void invalid() {
    auto f=cylinder();
    f.wall=10;reject(f);
    f.wall=-2;reject(f);
    f.wall=.001;reject(f);
    f=cylinder();f.midX=0;reject(f);
    f=cylinder();f.height=0;reject(f);
    f=cylinder();f.shiftY=std::numeric_limits<double>::quiet_NaN();reject(f);
    f=cylinder();f.endY=std::numeric_limits<double>::infinity();reject(f);
    f=cylinder();f.twist=-60.1;reject(f);
    // The following three positive-diameter stations still produce a
    // collapsed section inside the first half of the loft.
    f=cylinder();f.length=10;f.midX=2;f.endX=100;reject(f);
    // The outside stays open, but subtracting the wall pinches the bore
    // between stations. It must not be accepted as a through passage.
    f=cylinder();f.length=20;f.midX=12;f.endX=76;
    loftBody(f);
    f.wall=5;reject(f);
}
}
int main() {
    try {straight();sectionInterpolation();twisted();embeddedPin();invalid();}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Loft solid and hollow checks passed\n";
}
