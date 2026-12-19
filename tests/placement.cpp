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

void check(bool valid,const char* why) {
    if (!valid) throw std::runtime_error(why);
}
void near(double value,double expected,double tolerance=1.e-7) {
    if (!(std::abs(value-expected)<=tolerance*std::max(1.,std::abs(expected))))
        throw std::runtime_error(std::to_string(value)+" differs from "+std::to_string(expected));
}
template<class Fn> void reject(Fn fn) {
    try {fn();} catch (const std::runtime_error&) {return;}
    throw std::runtime_error("An invalid placement or operation succeeded.");
}

void checkPlacement() {
    const auto box=build(Part{});
    const auto turned=placed(box,{{10,20,30},{0,-1,0,1,0,0,0,0,1}});
    near(turned.low.x,-40); near(turned.low.y,20); near(turned.low.z,30);
    near(turned.high.x,10); near(turned.high.y,100); near(turned.high.z,40);
    near(turned.volume,40000); near(turned.area,10600);
    for (std::size_t i=0;i<box.triangles.size();++i) {
        const auto& original=box.triangles[i];
        const auto& moved=turned.triangles.at(i);
        check(original.face==moved.face,"Placement changed face ids.");
        near(moved.a.x,10-original.a.y);
        near(moved.a.y,20+original.a.x);
        near(moved.a.z,30+original.a.z);
        near(moved.normal.x,-original.normal.y);
        near(moved.normal.y,original.normal.x);
        near(moved.normal.z,original.normal.z);
    }
    near(turned.edges[0][0].x,10-box.edges[0][0].y);
    const auto stacked=placed(turned,{{1,-1,1}});
    near(stacked.low.x,-39); near(stacked.low.y,19); near(stacked.low.z,31);
    const auto group=compound({&box,&turned});
    check(group.valid && group.solids==2 && group.faces==12,"Assembly lost a body.");
    near(group.volume,80000); near(group.low.x,-40); near(group.high.z,40);
    check(group.edges.size()==2*box.edges.size(),"Missing edges.");
    check(group.triangles.at(box.triangles.size()).face==box.faces+turned.triangles[0].face,
          "Assembly must preserve part face ranges.");
    const auto file=std::filesystem::temp_directory_path()/("zx-assembly-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".step");
    writeStep(group,file);
    const auto reopened=readStep(file);
    std::filesystem::remove(file);
    check(reopened.solids==2,"STEP discarded a component.");
    near(reopened.volume,80000); near(reopened.low.x,-40); near(reopened.high.y,100);

    reject([&]{placed(box,{{},{2,0,0,0,1,0,0,0,1}});});
    reject([&]{placed(box,{{},{1,0,0,0,-1,0,0,0,1}});});
    reject([&]{placed(box,{{std::numeric_limits<double>::quiet_NaN(),0,0}});});
    reject([&]{placed({},{});});
    reject([]{compound({});});
    reject([&]{compound({&box,nullptr});});
}

void checkInspection() {
    const auto box=build(Part{});
    const auto b=placed(box,{{60,0,0}});
    near(inspectPair(box,b).volume,10000);
    near(inspectPair(b,box).distance,0);
    near(inspectPair(box,box).volume,40000);
    near(booleanResult(box,b,"cut").volume,30000);
    near(booleanResult(box,b,"common").volume,10000);
    near(booleanResult(box,b,"fuse").volume,70000);
    near(box.volume,40000); near(b.volume,40000);
    const auto touching=placed(box,{{80,0,0}});
    near(inspectPair(touching,box).volume,0);
    near(inspectPair(touching,box).distance,0);
    const auto separate=placed(box,{{83,54,0}});
    near(inspectPair(box,separate).distance,5);
    near(inspectPair(box,separate).volume,0);
    const auto sleeve=build({.profile=Part::Profile::Cylinder,.length=20,.holes=1,.diameter=10});
    const auto shaft=placed(build({.profile=Part::Profile::Cylinder,.length=8}),{{6,6,0}});
    const auto gap=inspectPair(sleeve,shaft);
    near(gap.volume,0); near(gap.distance,1);
    const auto snug=placed(shaft,{{1,0,0}});
    near(inspectPair(sleeve,snug).volume,0);
    near(inspectPair(sleeve,snug).distance,0);
    const auto offset=placed(shaft,{{2,0,0}});
    check(inspectPair(sleeve,offset).volume>0,"A displaced shaft must interfere.");
    // Test a tilted cylinder: transforming only its axis-aligned box would
    // overestimate the extents of the circular section.
    const double s=std::sqrt(.5);
    const auto spun=placed(shaft,{{},{s,-s,0,s,s,0,0,0,1}});
    near(spun.high.x,4); near(spun.low.x,-4);
    const auto inside=placed(shaft,{{0,0,1}});
    near(inspectPair(box,inside).volume,9*16*std::numbers::pi);
    const auto nested=placed(build({.length=2,.width=2,.thickness=2}),{{1,1,1}});
    near(inspectPair(nested,box).volume,8);
    reject([&]{inspectPair({},box);});
    reject([&]{booleanResult(box,separate,"common");});
    reject([&]{booleanResult(box,box,"cut");});
    reject([&]{booleanResult(box,b,"unsupported");});
}
}
int main() {
    try {
        checkPlacement();
        checkInspection();
        std::cout<<"Assembly geometry and inspection passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<"Assembly geometry failed: "<<e.what()<<'\n';
        return 1;
    }
}
