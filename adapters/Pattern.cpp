#include "Pattern.h"
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
constexpr int limit=96;
constexpr double radians=std::numbers::pi/180.;
void check(bool valid,const char* message) {
    if(!valid)throw std::runtime_error(message);
}
void validate(const Pattern& p) {
    check(p.columns>=1&&p.columns<=limit&&p.rows>=1&&p.rows<=limit&&p.rows*p.columns>1,
          "Choose at least two instances including the source, with counts from 1 to 96.");
    for(double n:{p.dx,p.dy,p.dz,p.cx,p.cy,p.angle})
        check(std::isfinite(n)&&std::abs(n)<=1.e6,"Pattern dimensions must be finite and in range.");
    if(p.circular){
        check(p.rows==1&&std::abs(p.angle)<=360,"Circular patterns use one row and a step within ±360 degrees.");
        for(int i=1;i<p.columns;++i)
            check(std::abs(std::remainder(i*p.angle,360.))>1.e-8,
                  "The angular step repeats a position. For a full circle, use 360 divided by the count.");
    }else{
        check(p.columns==1||std::hypot(p.dx,p.dz)>1.e-7,"Columns need a nonzero X or Z step.");
        check(p.rows==1||std::abs(p.dy)>1.e-7,"Rows need a nonzero Y step.");
    }
}

Vec inParent(const Pose& parent,Vec v) {
    const auto& m=parent.rotation;
    return {m[0]*v.x+m[3]*v.y+m[6]*v.z,m[1]*v.x+m[4]*v.y+m[7]*v.z,m[2]*v.x+m[5]*v.y+m[8]*v.z};
}
Vec undoHinge(const Component& c,Vec v) {
    if(c.mate!=4)return v;
    const auto a=std::cos(c.travel*radians),b=std::sin(c.travel*radians);
    if(c.axis=="X")return {v.x,a*v.y+b*v.z,a*v.z-b*v.y};
    if(c.axis=="Y")return {a*v.x-b*v.z,v.y,b*v.x+a*v.z};
    return {a*v.x+b*v.y,a*v.y-b*v.x,v.z};
}
struct Placement {
    double cs,sn;
    Vec translation;
    Vec turn(Vec v)const{return {cs*v.x-sn*v.y,sn*v.x+cs*v.y,v.z};}
    Vec shift(Vec point)const{
        auto q=turn(point);
        return {translation.x+q.x-point.x,translation.y+q.y-point.y,translation.z};
    }
};
Placement transform(const Pattern& p,int i) {
    if(!p.circular)return {1,0,{p.dx*(i%p.columns),p.dy*(i/p.columns),p.dz*(i%p.columns)}};
    const double theta=i*p.angle*radians;
    const double a=std::cos(theta),b=std::sin(theta);
    return {a,b,{(1-a)*p.cx+b*p.cy,(1-a)*p.cy-b*p.cx,0}};
}

Vec rotatedAngles(const Component& c,const Pose& parent,const Pose& pose,const Placement& move) {
    // Undo the parent's orientation and the current hinge angle before
    // extracting Rz Ry Rx. At gimbal lock take roll = 0.
    auto column=[&](int i){
        const auto& m=pose.rotation;
        return undoHinge(c,inParent(parent,move.turn({m[i],m[i+3],m[i+6]})));
    };
    auto x=column(0),y=column(1),z=column(2);
    const double horizontal=std::hypot(x.x,x.y);
    const double pitch=std::atan2(-x.z,horizontal);
    if(horizontal<1.e-12)return {0,pitch/radians,std::atan2(-y.x,y.y)/radians};
    return {std::atan2(y.z,z.z)/radians,pitch/radians,std::atan2(x.y,x.x)/radians};
}

// When the target lands on another actual hole, link to that hole rather
// than encoding its spacing as an offset. Future pitch edits then propagate.
void followHole(Component& c,const Assembly& a,const Build& b,const Placement& move,Vec& delta) {
    if(c.mate!=2&&!(c.mate>=3&&(c.target=="Hole"||c.target=="HoleTop")))return;
    const auto& shape=a.parts.at(c.parent).shape;
    int count=shape.kind==Kind::Gear?shape.webHoles:shape.count;
    auto hole=[&](int i){
        return worldAnchor(a,b,c.parent,c.mate==2?"Hole":c.target,i,{});
    };
    auto origin=hole(c.hole),step=move.shift(origin);
    for(int i=0;i<count;++i){
        auto h=hole(i);
        Vec d{h.x-origin.x,h.y-origin.y,h.z-origin.z};
        if(std::hypot(d.x-step.x,d.y-step.y,d.z-step.z)>1.e-7)continue;
        c.hole=i;
        delta={delta.x-d.x,delta.y-d.y,delta.z-d.z};
        return;
    }
}

void placeRoot(Component& c,int index,const Assembly& input,const Build& b,
               const Placement& move,bool circular) {
    // Anchored mates store the offset of their pivot, not the solid origin.
    const auto& pose=b.poses.at(index);
    const auto parent=c.parent<0?Pose{}:b.poses.at(c.parent);
    auto pivot=c.mate<3?pose.origin:worldAnchor(input,b,index,c.source,c.sourceHole,{});
    auto delta=move.shift(pivot);
    followHole(c,input,b,move,delta);
    auto v=inParent(parent,delta);
    c.offset={c.offset.x+v.x,c.offset.y+v.y,c.offset.z+v.z};
    for(double n:{c.offset.x,c.offset.y,c.offset.z})
        check(std::abs(n)<=1.e6,"Pattern extends beyond the component position range.");
    if(circular)c.angles=rotatedAngles(c,parent,pose,move);
}
}

Assembly patterned(const Assembly& input,int index,const Pattern& p,const Build& model) {
    validate(p);
    check(input.parts.size()<=limit&&index>=0&&index<int(input.parts.size()),"Select an existing component.");
    check(model.poses.size()==input.parts.size()&&model.local.size()==input.parts.size(),"Rebuild the source assembly first.");
    // Components are ordered parent-first, but separate branches may interleave.
    std::vector<int> branch;
    std::vector<int> slot(input.parts.size(),-1);
    qint64 embedded=0,perCopy=0;
    for(int i=0;i<int(input.parts.size());++i){
        const auto& c=input.parts[i];
        check(c.parent>=-1&&c.parent<i,"A pattern needs a valid assembly tree.");
        embedded+=c.step.size();
        if(i!=index&&!(p.children&&c.parent>=0&&slot[c.parent]>=0))continue;
        slot[i]=int(branch.size());
        branch.push_back(i);
        perCopy+=c.step.size();
    }
    const int copies=p.columns*p.rows-1;
    const auto total=input.parts.size()+copies*branch.size();
    check(total<=limit,"A pattern cannot exceed 96 components. Reduce the count or omit descendants.");
    check(embedded+copies*perCopy<=48LL*1024*1024,"Embedded STEP copies would exceed the assembly file limit.");

    Assembly result=input;
    result.parts.reserve(total);
    for(int i=1;i<=copies;++i){
        const int base=int(result.parts.size());
        const auto suffix=QString(" · %1").arg(i+1);
        for(int old:branch){
            auto c=input.parts[old];
            c.name.truncate(120-suffix.size());
            if(!c.name.isEmpty()&&c.name.back().isHighSurrogate())c.name.chop(1);
            c.name+=suffix;
            if(old==index)placeRoot(c,index,input,model,transform(p,i),p.circular);
            else c.parent=base+slot[c.parent];
            result.parts.push_back(std::move(c));
        }
    }
    return result;
}

Assembly patterned(const Assembly& input,int index,const Pattern& p) {
    return patterned(input,index,p,rebuild(input));
}
} // namespace zx
