#include "adapters/Wall.h"
#include "adapters/HousingDemo.h"
#include "adapters/Variants.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>
#include <stdexcept>

using namespace zx;

namespace {
void require(bool ok,const char* why) {
    if(!ok)throw std::runtime_error(why);
}
void near(double actual,double expected) {
    if(!(std::abs(actual-expected)<=1e-8*std::max(1.,std::abs(expected))))
        throw std::runtime_error("Expected "+std::to_string(expected)+", got "+std::to_string(actual));
}
template<class F> void reject(F operation) {
    try {operation();}catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid surface measurement accepted.");
}
void check(const WallAnalysis& a) {
    require(a.surface&&a.facetNormalCount==0,"CAD measurements require surface normals");
    require(a.total.count==int(a.samples.size()),"Wrong total count");
    near(a.total.area,std::accumulate(a.total.areas.begin(),a.total.areas.end(),0.));
    int measured=0;
    for(const auto& ray:a.samples){
        if(ray.kind==WallClass::Unresolved){
            require(ray.opposite==0&&ray.distance==0,"Unexpected result for an ambiguous exit");
        }else{
            ++measured;
            require(ray.opposite>0&&ray.opposite<=int(a.faces.size()),"Invalid target ID");
            near(ray.distance,std::hypot(ray.from.x-ray.to.x,ray.from.y-ray.to.y,ray.from.z-ray.to.z));
        }
    }
    require(measured==a.total.measured,"Wrong accepted count");
}
void plate(const Geometry& box){
    auto a=analyzeSurfaceWall(box,10,50);
    check(a);
    near(a.total.area,10600);near(a.total.areas[1],9600);near(a.total.areas[2],1000);
    near(a.total.minMm,10);near(a.total.maxMm,80);
    reclassifyWall(a,box,11,45);
    check(a);
    near(a.total.areas[0],8000);near(a.total.areas[2],2600);
}
void cylinder(){
    // Both sides of the diameter lie on a single curved face.
    const auto solid=build(Part{Part::Profile::Cylinder,20,20,40});
    const auto a=analyzeSurfaceWall(solid,20,40);
    check(a);
    near(a.total.minMm,20);near(a.total.areas[1],a.total.area);
    bool same=false;
    for(std::size_t i=0;i<a.samples.size();++i)
        if(a.samples[i].opposite==solid.triangles[i].face){
            same=true;
            near(a.samples[i].distance,20);
        }
    require(same,"Opposite side of same face ignored");
    // A hollow cylinder ends at its bore, not on the far side of the cavity.
    auto tube=revolveProfile({{8,0},{10,0},{10,18},{8,18}},360);
    Pose pose;
    pose.rotation={0,0,1,1,0,0,0,1,0};pose.origin={120,-90,220};
    auto b=analyzeSurfaceWall(placed(tube,pose),2,18);
    check(b);near(b.total.minMm,2);near(b.total.maxMm,18);
    near(b.total.areas[1],b.total.area);
}
void housing(){
    auto model=housingDemo();
    for(double d:{2.,3.,3.5,4.}){
        auto variant=applyVariant(model,QJsonArray{QJsonObject{{"name","wall"},{"value",d}}});
        auto g=rebuild(variant).world.front();
        auto a=analyzeSurfaceWall(*g,3.,7.);
        check(a);near(a.total.minMm,d);
        const auto& f=a.faces.at(11);
        require(f.measured>0&&f.measured==f.count,"Incomplete exterior groove");
        near(f.minMm,d);near(f.maxMm,d);
        require((a.total.areas[0]>0)==(d<3),"CAD wall classified below nominal threshold");
        for(std::size_t i=0;i<a.samples.size();++i){
            if(g->triangles[i].face!=12)continue;
            const auto& ray=a.samples[i];
            require(ray.opposite==24,"Ray crossed a void");
            near(std::hypot(ray.from.x,ray.from.y),24+d);
            near(std::hypot(ray.to.x,ray.to.y),24);
        }
        if(d==3){
            const auto mesh=analyzeWall(*g,3.,7.);
            require(!mesh.surface&&mesh.faces.at(11).minMm<2.999,"Missing mesh chord error on 3 mm cylinder");
            reclassifyWall(a,*g,3.01,7.);
            near(a.faces.at(11).areas[0],a.faces.at(11).area);
            auto stale=*g;
            std::swap(stale.triangles.front().a,stale.triangles.front().b);
            reject([&]{reclassifyWall(a,stale,3,7);});
        }
    }
}
void oblique(){
    // The lower arm of this C profile has an oblique inner wall (>45°).
    // Samples from y=0 must not continue through air to the upper arm.
    Feature f;f.kind=Kind::Sketch;f.height=4;
    f.points={{0,0},{12,0},{12,12},{3,1},{3,14},{12,14},{12,17},{0,17}};
    const auto shape=makeFeature(f);
    const auto a=analyzeSurfaceWall(shape,1,10);
    check(a);
    int count=0;
    for(std::size_t i=0;i<a.samples.size();++i){
        const auto& t=shape.triangles[i];
        if(t.a.y==0&&t.b.y==0&&t.c.y==0){
            ++count;
            require(a.samples[i].kind==WallClass::Unresolved,"Oblique first exit was skipped");
        }
    }
    require(count>0,"Missing base of profile");
}
void invalid(){
    auto g=build(Part{});
    reject([&]{analyzeSurfaceWall(g,10,10);});
    auto stale=g;
    std::swap(stale.triangles.front(),stale.triangles.at(1));
    auto a=analyzeSurfaceWall(stale,5,12);
    require(!a.faces.front().measured,"Stale UV association silently measured on mesh");
    stale=g;stale.solid.reset();
    reject([&]{analyzeSurfaceWall(stale,5,12);});
    stale=g;stale.faces+=1;
    reject([&]{analyzeSurfaceWall(stale,5,12);});
    stale=g;stale.triangles.resize(25001,stale.triangles.front());
    reject([&]{analyzeSurfaceWall(stale,5,12);});
    stale.faces=100;stale.triangles.resize(25000);
    reject([&]{analyzeSurfaceWall(stale,5,12);});
}
}
int main() {
    try{
        const auto box=build(Part{});
        plate(box);
        Pose pose;
        pose.origin={1e7,-1e7,4e7};pose.rotation={.6,0,.8,0,1,0,-.8,0,.6};
        plate(placed(box,pose));
        cylinder();housing();oblique();invalid();
        std::cout<<"CAD surface endpoints, threshold equality, trims and rejection checks passed.\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
