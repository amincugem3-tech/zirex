#include "adapters/Wall.h"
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
    if(!ok)throw std::runtime_error(why);
}
void near(double actual,double expected,double tolerance=1e-8) {
    if(!(std::abs(actual-expected)<=tolerance*std::max(1.,std::abs(expected))))
        throw std::runtime_error("Expected "+std::to_string(expected)+", got "+std::to_string(actual));
}
template<class F> void reject(F operation) {
    try {operation();}catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid wall input accepted.");
}
void check(const WallAnalysis& analysis) {
    double sum=0;
    int count=0, measured=0;
    for(const auto& f:analysis.faces) {
        near(f.area,std::accumulate(f.areas.begin(),f.areas.end(),0.));
        if(f.measured)near(analysis.samples.at(f.thinnest).distance,f.minMm);
        else require(f.thinnest==-1,"No representative for unresolved faces");
        sum+=f.area;count+=f.count;measured+=f.measured;
    }
    const auto& s=analysis.total;
    near(s.area,sum);
    near(s.area,std::accumulate(s.areas.begin(),s.areas.end(),0.));
    require(count==s.count&&s.count==int(analysis.samples.size()),"Wrong total count");
    require(measured==s.measured,"Wrong resolved count");
    for(const auto& v:analysis.samples) {
        if(v.kind==WallClass::Unresolved)require(!v.opposite&&v.distance==0,"Invalid missing data");
        else {
            require(v.opposite>0&&v.opposite<=int(analysis.faces.size()),"Invalid target");
            near(v.distance,std::hypot(v.to.x-v.from.x,v.to.y-v.from.y,v.to.z-v.from.z));
        }
    }
}

void plate(const Geometry& g) {
    // All six faces contribute. The three pairs are 10, 50 and 80 mm apart.
    auto a=analyzeWall(g,10,50);
    check(a);
    const auto& s=a.total;
    require(a.facetNormalCount==0,"Missing B-rep normals");
    near(s.area,10600); near(s.minMm,10); near(s.maxMm,80);
    near(s.areas[0],0); near(s.areas[1],9600);near(s.areas[2],1000);near(s.areas[3],0);
    near(s.weightedSum,240000);
    const auto saved=a.samples;
    reclassifyWall(a,g,11,45);
    check(a);near(s.areas[0],8000);near(s.areas[1],0);near(s.areas[2],2600);
    reclassifyWall(a,g,1,9);
    check(a);near(s.areas[2],10600);
    for(size_t i=0;i<saved.size();++i) {
        near(saved[i].distance,a.samples[i].distance);
        require(saved[i].opposite==a.samples[i].opposite,"Reclassification changed the measured face");
    }
}
void tube(){
    // The annular walls are 2 mm apart. A ray must stop at the bore, not
    // measure across the air gap. Allow the mesh chord approximation.
    auto g=revolveProfile({{8,0},{10,0},{10,18},{8,18}},360);
    const auto a=analyzeWall(g,2.1,17);
    check(a);
    near(a.total.minMm,2,.002);
    near(a.total.maxMm,18);
    require(!a.facetNormalCount,"Missing cylindrical normals");
    require(a.total.areas[0]>1900&&a.total.areas[2]>210,"Missing tube sides or ends");
    near(a.total.areas[3],0);
    auto cylinder=build(Part{Part::Profile::Cylinder,20,20,40});
    auto solid=analyzeWall(cylinder,19,21);
    bool same=false;
    for(size_t i=0;i<solid.samples.size();i++) {
        const auto& s=solid.samples[i];
        if(s.opposite==cylinder.triangles[i].face) {
            same=true;near(s.distance,20,.002);
        }
    }
    require(same,"Opposite side of one curved face was ignored");
}
void obstructed() {
    Geometry g;g.faces=4;
    // The near pair shares a diagonal through the sample. Its non-opposing
    // slopes must not let the ray fall through to a farther wall at z=5.
    g.triangles={{{-1,-1,0},{0,2,0},{1,-1,0},{},1},
                 {{-1,-1,1},{1,-1,5},{1,1,5},{},2},
                 {{-1,-1,1},{1,1,5},{-1,1,1},{},3},
                 {{-1,-1,5},{1,-1,5},{0,2,5},{},4}};
    auto a=analyzeWall(g,1,3);
    check(a);
    require(a.facetNormalCount==4&&a.samples[0].kind==WallClass::Unresolved,"Oblique exit accepted");
    // Make the near surfaces exactly 45 degrees. The shared edge must hit.
    for(int i:{1,2}) {
        auto& t=g.triangles[i];
        for(auto p:{&t.a,&t.b,&t.c})p->z=3+p->x;
    }
    a=analyzeWall(g,1,3);check(a);
    require(a.samples[0].opposite==2&&a.samples[0].kind==WallClass::InRange,"Wrong first exit");
    near(a.samples[0].distance,3);
    g.triangles.resize(1);g.faces=1;
    a=analyzeWall(g,1,3);check(a);
    require(!a.total.measured&&a.total.thinnest==-1,"Unresolved sample counted as measured");
    near(a.total.areas[3],3);near(a.total.minMm,0);near(a.total.maxMm,0);
}
void invalid(){
    auto g=build(Part{});
    auto a=analyzeWall(g,5,12);
    double nan=std::numeric_limits<double>::quiet_NaN(),inf=std::numeric_limits<double>::infinity();
    for(double lower:{-1.,0.,12.,13.,inf,nan})reject([&]{reclassifyWall(a,g,lower,12);});
    near(a.lower,5);
    for(double upper:{-1.,0.,5.,100001.,inf,nan})reject([&]{analyzeWall(g,5,upper);});
    auto moved=g;
    moved.triangles.front().a.x+=1;
    reject([&]{reclassifyWall(a,moved,2,3);});
    a.samples.pop_back();reject([&]{reclassifyWall(a,g,2,3);});
    g.triangles.front().face=0; reject([&]{analyzeWall(g,1,2);});
    g.triangles.front().face=1;g.triangles.front().a=g.triangles.front().b;
    reject([&]{analyzeWall(g,1,2);});
    g.triangles.front().a.z=nan;reject([&]{analyzeWall(g,1,2);});
    g.triangles.clear();reject([&]{analyzeWall(g,1,2);});
}
}
int main() {
    try{
        const auto box=build(Part{});
        plate(box);
        Pose pose;
        pose.origin={1e7,-1e7,4e7};
        pose.rotation={.6,0,.8,0,1,0,-.8,0,.6};
        plate(placed(box,pose));
        tube();obstructed();invalid();
        std::cout<<"Wall lengths, classifications, placements and failure cases verified.\n";
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
