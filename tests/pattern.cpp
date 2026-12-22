#include "adapters/Pattern.h"
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace zx;
void check(bool valid,const char* why) {
    if(!valid)throw std::runtime_error(why);
}
void near(double value,double target) {
    if(!(std::abs(value-target)<1.e-7))
        throw std::runtime_error(std::to_string(value)+" differs from "+std::to_string(target));
}
template<class Fn>void reject(Fn fn) {
    try{fn();}
    catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid pattern succeeded.");
}

// A child with an off-centre pivot and two descendants, separated by a
// sibling. The parent's rotated frame is deliberately not world aligned.
Assembly fixture() {
    Assembly a;
    auto bed=preset(Kind::Plate);
    bed.offset={40,50,5};bed.angles={31,24,-50};
    auto arm=preset(Kind::Plate);
    arm.parent=0;arm.mate=4;arm.axis="Y";arm.travel=35;
    arm.angles={-14,15,85};arm.offset={4,-8,2};arm.source="Left";
    auto bolt=preset(Kind::Bolt);
    bolt.parent=1;bolt.mate=1;bolt.offset={-20,0,9};
    auto sleeve=preset(Kind::Cylinder);sleeve.parent=0;
    auto nut=preset(Kind::Nut);nut.parent=2;nut.mate=1;
    a.parts={bed,arm,bolt,sleeve,nut};
    return a;
}
void grid() {
    const auto a=fixture();
    auto model=rebuild(a);
    Pattern p;
    p.columns=3;p.rows=2;p.dx=65;p.dy=-100;p.dz=7;
    auto copy=patterned(a,1,p,model);
    check(a.parts.size()==5&&copy.parts.size()==20,"Wrong grid size.");
    auto built=rebuild(copy,&model);
    for(int n=1;n<6;++n){
        int root=5+(n-1)*3;
        check(copy.parts[root].parent==0&&copy.parts[root].mate==4,"Lost original joint.");
        check(copy.parts[root+1].parent==root&&copy.parts[root+2].parent==root+1,"Broken branch.");
        int slot=root;
        for(int src:{1,2,4}){
            const auto& u=model.poses[src];
            const auto& v=built.poses[slot++];
            near(v.origin.x,u.origin.x+(n%3)*65);
            near(v.origin.y,u.origin.y-(n/3)*100);
            near(v.origin.z,u.origin.z+(n%3)*7);
            for(int j=0;j<9;++j)near(u.rotation[j],v.rotation[j]);
        }
    }
    copy.parts[5].travel=60;
    const auto moved=rebuild(copy,&built);
    near(moved.poses[1].origin.x,model.poses[1].origin.x);
    check(std::abs(moved.poses[7].origin.x-built.poses[7].origin.x)>1.e-4,"Copied joint lost its children.");
    p.children=false;p.columns=1;
    copy=patterned(a,1,p,model);
    check(copy.parts.size()==6,"Unexpected descendant.");
    near(rebuild(copy,&model).poses.back().origin.y,model.poses[1].origin.y-100);
}
void quarterTurn(const Pose& a,const Pose& b) {
    // -90 degrees around (10,20).
    near(b.origin.x,10+(a.origin.y-20));
    near(b.origin.y,20-(a.origin.x-10));
    near(b.origin.z,a.origin.z);
    for(int j=0;j<3;++j){
        near(b.rotation[j],a.rotation[j+3]);
        near(b.rotation[j+3],-a.rotation[j]);
        near(b.rotation[j+6],a.rotation[j+6]);
    }
}
void circular() {
    Pattern p;
    p.circular=true;p.columns=4;p.angle=-90;p.cx=10;p.cy=20;
    auto a=fixture();
    for(auto axis:{"X","Y","Z"}){
        a.parts[1].axis=axis;
        for(int mate:{4,5}){
            a.parts[1].mate=mate;
            auto copy=patterned(a,1,p);
            auto built=rebuild(copy);
            int next=5;
            for(int src:{1,2,4}){
                for(int i=0;i<3;++i){
                    quarterTurn(built.poses[src],built.poses[next+3*i]);
                    src=next+3*i;
                }
                ++next;
            }
        }
    }
    for(double sign:{-1.,1.}){
        a.parts[0].angles={45,sign*90.,17};
        p.children=false;
        auto built=rebuild(patterned(a,0,p));
        quarterTurn(built.poses[0],built.poses[5]);
    }
}
void holeLinks() {
    Assembly a;
    auto bolt=preset(Kind::Bolt);bolt.parent=0;bolt.mate=2;
    a.parts={preset(Kind::Flange),bolt};
    Pattern p;
    p.circular=true;p.columns=6;p.angle=60;
    auto copy=patterned(a,1,p);
    QTemporaryDir tmp;
    check(tmp.isValid(),"No temporary directory.");
    const auto path=tmp.filePath("array.zasm");
    saveAssembly(copy,path);
    copy=loadAssembly(path);
    copy.parts[0].shape.pitch=80;
    const auto built=rebuild(copy);
    for(int i=0;i<6;++i){
        check(copy.parts[1+i].hole==i,"Bolt failed to follow flange hole.");
        auto pos=built.poses[1+i].origin;
        near(std::hypot(pos.x,pos.y),40);
    }

    auto plate=preset(Kind::Plate);plate.shape.count=3;plate.shape.pitch=20;
    bolt.mate=3;bolt.source="Origin";bolt.target="HoleTop";
    a.parts={plate,bolt};
    p=Pattern{};p.columns=3;p.dx=20;
    copy=patterned(a,1,p);
    check(copy.parts[3].hole==2,"Grid lost its plate hole.");
    copy.parts[0].shape.pitch=23;
    near(rebuild(copy).poses.back().origin.x,23);
}
void limits() {
    const auto a=fixture();
    auto b=rebuild(a);
    Pattern p;
    auto run=[&]{patterned(a,1,p,b);};
    reject([&]{patterned(a,-1,p,b);});
    reject([&]{patterned(a,5,p,b);});
    p.columns=1;reject(run);
    p.columns=32;reject(run); // 5 plus 31 copies of 3 components
    p.columns=std::numeric_limits<int>::max();reject(run);
    p.columns=2;p.dx=0;reject(run);
    p.dz=1;p.rows=2;p.dy=0;reject(run);
    p.rows=1;p.dz=std::numeric_limits<double>::quiet_NaN();reject(run);
    p=Pattern{};p.circular=true;p.columns=5;reject(run);
    p.columns=4;p.angle=0;reject(run);
    p.angle=60;p.rows=2;reject(run);
    p=Pattern{};p.dx=1.e6;p.columns=4;reject(run);
    p=Pattern{};p.children=false;p.columns=92;
    check(patterned(a,1,p,b).parts.size()==96,"Failed at exact part limit.");
}
} // namespace
int main() {
    try {
        grid();circular();holeLinks();limits();
        std::cout<<"Assembly pattern checks passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
