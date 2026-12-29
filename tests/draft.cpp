#include "adapters/Draft.h"
#include "adapters/DraftDemo.h"
#include "adapters/Parameters.h"
#include <numbers>
#include "ports/Mechanics.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <numeric>
#include <stdexcept>

using namespace zx;
namespace {
void require(bool ok,const char* why) {
    if(!ok) throw std::runtime_error(why);
}
void near(double actual,double expected) {
    if(!(std::abs(actual-expected)<=1e-8*std::max(1.,std::abs(expected))))
        throw std::runtime_error("Expected "+std::to_string(expected)+", got "+std::to_string(actual));
}
template<class F> void reject(F f) {
    try { f(); } catch(const std::runtime_error&) { return; }
    throw std::runtime_error("Invalid draft input was accepted.");
}
void check(const DraftAnalysis& a,double pos,double neg,double shallow,double blocked) {
    near(a.total.area,pos+neg+shallow+blocked);
    near(a.total.areas[0],pos); near(a.total.areas[1],neg);
    near(a.total.areas[2],shallow); near(a.total.areas[3],blocked);
    double sum=0;
    int count=0;
    for(const auto& f:a.faces) {
        near(f.area,std::accumulate(f.areas.begin(),f.areas.end(),0.));
        sum+=f.area; count+=f.count;
    }
    near(sum,a.total.area);
    require(count==a.total.count && count==int(a.facets.size()),"Wrong facet count");
    for(const auto& f:a.facets)
        require((f.kind==DraftClass::Blocked)==(f.blocker>0),"Inconsistent blocker index");
}
void plate() {
    const auto box=build(Part{});
    const auto vertical=analyzeDraft(box,{0,0,9},0);
    check(vertical,4000,4000,2600,0);
    near(vertical.total.minAngle,-90); near(vertical.total.maxAngle,90);
    require(int(vertical.faces.size())==box.faces,"Missing plate faces");
    const auto oblique=analyzeDraft(box,{1,0,std::sqrt(3.)},29.999);
    near(oblique.direction.x,.5); near(oblique.direction.z,std::sqrt(.75));
    check(oblique,4500,4500,1600,0);
    // Exactly on the threshold is shallow; doubling a direction has no effect.
    check(analyzeDraft(box,{2,0,2*std::sqrt(3.)},30),4000,4000,2600,0);
    check(analyzeDraft(box,{1,1,1},45),0,0,10600,0);
    check(analyzeDraft(box,{1e-250,0,0},2),500,500,9600,0);
    check(analyzeDraft(box,{0,-1e290,0},2),800,800,9000,0);
}
void recess() {
    // Extrude a C profile. Both inside ledges of the 6 x 4 recess block
    // each other when pulling along Y. The same part releases along Z.
    Feature f;
    f.kind=Kind::Sketch;
    f.points={{0,0},{8,0},{8,2},{2,2},{2,6},{8,6},{8,8},{0,8}};
    f.height=3;
    auto c=makeFeature(f);
    near(c.area,212);
    const auto forward=analyzeDraft(c,{0,1,0},2);
    const auto backward=analyzeDraft(c,{0,-1,0},2);
    check(forward,24,24,128,36);
    check(backward,24,24,128,36);
    check(analyzeDraft(c,{0,0,1},2),40,40,132,0);
    for(size_t i=0;i<c.triangles.size();++i) {
        const auto& left=forward.facets[i];
        const auto& right=backward.facets[i];
        near(left.angle,-right.angle);
        require(left.blocker==right.blocker,"Blocker changed on reversal");
        if(left.kind==DraftClass::Blocked) {
            require(left.blocker!=c.triangles[i].face,"Ledge blocked by itself");
            near(forward.faces.at(left.blocker-1).minAngle,-left.angle);
        }
        if(left.kind==DraftClass::Positive)
            require(right.kind==DraftClass::Negative,"Pull side did not flip");
    }
    Pose pose;
    pose.rotation={0,-1,0,1,0,0,0,0,1};
    pose.origin={1e7,-1e7,4e7};
    check(analyzeDraft(placed(c,pose),{-1,0,0},2),24,24,128,36);
    // Distinct facets on a single curved face may obscure one another.
    for(auto& t:c.triangles) t.face=1;
    c.faces=1;
    check(analyzeDraft(c,{0,1,0},2),24,24,128,36);
}
void curvedWall() {
    // The sample's 5 mm conical nose has a small and constant radial relief.
    // Using each tessellated chord gives a mixed result around 3 degrees.
    for(double relief:{.1,.2,1.}) {
        auto a=draftDemo();
        a.parameters.at(2).value=relief;
        updateParameters(a);
        const auto build=rebuild(a);
        const auto& g=*build.world.at(0);
        const double nominal=std::atan(relief/5)*180/std::numbers::pi;
        auto inspect=[&](const Geometry& part,Vec pull){
            auto analysis=analyzeDraft(part,pull,3);
            const auto& nose=analysis.faces.at(13);
            require(analysis.facetNormalCount==0,"B-rep normals missing for the grommet");
            near(nose.minAngle,nominal);near(nose.maxAngle,nominal);
            near(nose.areas[nominal<=3?2:0],nose.area);
            near(analysis.faces.at(17).minAngle,0); // cylindrical bore
            require(analysis.faces.at(16).minAngle>0,"Reversed inlet normal");
        };
        inspect(g,{0,0,1});
        Pose pose;
        pose.rotation={0,0,1,1,0,0,0,1,0};
        pose.origin={-84,120,255};
        inspect(placed(g,pose),{1,0,0});
        if(relief==.2) {
            Geometry detached=g;
            detached.solid.reset();
            auto fallback=analyzeDraft(detached,{0,0,1},3);
            require(fallback.facetNormalCount==fallback.total.count,"Detached mesh fallback count");
            auto stale=g;
            std::swap(stale.triangles.front(),stale.triangles.at(1));
            const auto mismatched=analyzeDraft(stale,{0,0,1},3);
            require(mismatched.facetNormalCount==mismatched.faces.front().count,
                    "Unexpected UV association after reordering the mesh");
        }
    }
}
void boundaryHit() {
    // A ray from the first facet's centroid hits exactly the diagonal
    // shared by faces 2 and 3. The second layer must not win.
    Geometry g;
    g.faces=4;
    g.triangles={{{-1,-1,0},{1,-1,0},{0,2,0},{},1},
                 {{-2,-2,1},{2,2,1},{2,-2,1},{},2},
                 {{-2,-2,1},{-2,2,1},{2,2,1},{},3},
                 {{-1,-1,4},{0,2,4},{1,-1,4},{},4}};
    auto a=analyzeDraft(g,{0,0,1},0);
    require(a.facets[0].blocker==2,"A shared edge leaked or returned a farther blocker");
}
void errors() {
    auto g=build(Part{});
    const double inf=std::numeric_limits<double>::infinity(),nan=std::numeric_limits<double>::quiet_NaN();
    for(double limit:{-.001,45.001,nan,inf}) reject([&]{analyzeDraft(g,{0,0,1},limit);});
    for(Vec dir:{Vec{},Vec{1,nan,2},Vec{inf,0,1}}) reject([&]{analyzeDraft(g,dir,1);});
    auto bad=[&]{analyzeDraft(g,{0,0,1},0);};
    g.triangles[0].face=0; reject(bad);
    g.triangles[0].face=1; g.triangles[0].b=g.triangles[0].a; reject(bad);
    g.triangles[0].a.z=nan; reject(bad);
    g.triangles.clear(); reject(bad);
}
}
int main() {
    try {
        plate(); recess(); curvedWall(); boundaryHit(); errors();
        std::cout<<"Draft directions, areas, undercuts and invalid inputs verified.\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
