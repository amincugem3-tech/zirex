#include "adapters/Section.h"
#include "adapters/Parameters.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace {
using namespace zx;
constexpr double pi=std::numbers::pi_v<double>;
void check(bool valid,const char* why){
    if(!valid)throw std::runtime_error(why);
}
void near(double actual,double expected,double tolerance=1.e-7){
    if(!(std::abs(actual-expected)<tolerance*std::max(1.,std::abs(expected))))
        throw std::runtime_error(std::to_string(actual)+" differs from "+std::to_string(expected));
}
template<class Fn>void reject(Fn fn){
    try{fn();}
    catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid section was accepted.");
}

void checkLoops(const Section& s){
    for(const auto& part:s.parts){
        int outer=0;
        for(const auto& loop:part.loops){
            outer+=!loop.hole;
            check(!loop.edges.empty(),"Missing boundary edges.");
            auto last=loop.edges.back().points.back();
            for(const auto& edge:loop.edges){
                const auto& p=edge.points;
                check(p.size()>=2,"Empty section curve.");
                near(last.x,p.front().x);
                near(last.y,p.front().y);
                if(edge.type==SectionEdge::Circle||edge.type==SectionEdge::Arc){
                    const auto onCircle=[&](Vec sample,double angle){
                        near(sample.x,edge.center.x+edge.radius*std::cos(angle*pi/180));
                        near(sample.y,edge.center.y+edge.radius*std::sin(angle*pi/180));
                    };
                    onCircle(p.front(),edge.start);
                    onCircle(p.back(),edge.start+edge.sweep);
                }
                last=p.back();
            }
        }
        check(outer==part.regions,"Wrong number of regions.");
    }
}

void rectangular(){
    Assembly a;
    auto& plate=a.parts.emplace_back();
    plate.name="Test plate";
    plate.offset={21,32,43};
    const auto b=rebuild(a);
    const auto bounds=sectionRange(b,"Z");
    near(bounds.first,43);near(bounds.second,53);
    for(double z:{43.,47.,53.}){
        const auto s=sectionAt(a,b,"Z",z);
        near(s.area,4000);near(s.perimeter,260);
        near(s.center.x,21);near(s.center.y,32);
        near(s.iuu,4000*2500/12.);near(s.ivv,4000*6400/12.);
        near(s.iuv,0);near(s.iMin,s.iuu);near(s.iMax,s.ivv);
        check(s.parts.size()==1&&s.parts[0].name=="Test plate","Missing component name.");
        checkLoops(s);
    }
    const auto x=sectionAt(a,b,"X",21);
    check(x.uAxis=="Y"&&x.vAxis=="Z","Invalid X plane.");
    near(x.area,500);near(x.center.x,32);near(x.center.y,48);
    const auto y=sectionAt(a,b,"Y",32);
    check(y.uAxis=="Z"&&y.vAxis=="X","Invalid Y plane.");
    near(y.area,800);near(y.center.x,48);near(y.center.y,21);
    check(sectionAt(a,b,"Z",54).parts.empty(),"Out of range plane produced a section.");
    reject([&]{sectionAt(a,b,"XY",0);});
    reject([&]{sectionAt(a,b,"Z",0,2);});
    reject([&]{sectionRange(b,"Z",-1);});
    reject([&]{sectionAt(a,b,"Z",std::numeric_limits<double>::quiet_NaN());});
    reject([&]{sectionAt(a,{},"Z",0);});
    plate.angles.z=30;
    plate.offset={920000,-840000,700000};
    const auto s=sectionAt(a,rebuild(a),"Z",700005);
    const double minor=4000*2500/12.,major=4000*6400/12.;
    near(s.area,4000);near(s.iuu,.75*minor+.25*major);
    near(s.ivv,.25*minor+.75*major);
    near(s.iuv,std::sqrt(3.)*(major-minor)/4);
    near(s.iMin,minor);near(s.iMax,major);
    near(s.center.x-plate.offset.x,0);near(s.center.y-plate.offset.y,0);
}

void ring(){
    Assembly a;
    a.parts.push_back(preset(Kind::Cylinder));
    auto b=rebuild(a);
    const auto r=sectionAt(a,b,"Z",8);
    near(r.area,pi*(400-64));
    near(r.perimeter,2*pi*(20+8));
    near(r.iuu,pi*(400*400-64*64)/4);
    near(r.ivv,r.iuu);near(r.iuv,0);
    check(r.parts[0].loops.size()==2,"Missing bore.");
    for(const auto& loop:r.parts[0].loops){
        check(loop.edges.size()==1&&loop.edges[0].type==SectionEdge::Circle,"Lost analytic circle.");
        near(loop.edges[0].radius,loop.hole?8:20);
        near(loop.edges[0].sweep,loop.hole?-360:360);
    }
    checkLoops(r);
    const auto x=sectionAt(a,b,"X",0);
    near(x.area,2*12*24);near(x.perimeter,4*(12+24));
    check(x.parts.at(0).regions==2,"A longitudinal bore should split the section.");
    checkLoops(x);
    check(sectionAt(a,b,"X",20).parts.empty(),"Line tangency has no section area.");

    // An inclined cylinder yields two noncircular curves. Measurements
    // use the actual ellipse even though exports use sampled contours.
    a.parts[0].angles.x=20;
    const double c=std::cos(20*pi/180);
    const auto ellipse=sectionAt(a,rebuild(a),"Z",12*c);
    near(ellipse.area,r.area/c);
    near(ellipse.iuu,r.iuu/(c*c*c));
    near(ellipse.ivv,r.ivv/c);
    check(ellipse.parts[0].loops.at(0).edges.at(0).type==SectionEdge::Polyline,"Expected sampled ellipse.");
    checkLoops(ellipse);

    // Check an oblique cut against independent periodic quadrature of
    // both ellipses, where low-order perimeter estimates become inaccurate.
    a.parts[0].shape.height=240;
    a.parts[0].angles.x=75;
    const double ratio=std::cos(75*pi/180);
    const auto oblique=sectionAt(a,rebuild(a),"Z",120*ratio);
    double perimeter=0;
    for(int k=0;k<1024;++k){
        const double t=2*pi*k/1024;
        perimeter+=(20+8)*std::hypot(std::sin(t),std::cos(t)/ratio)*2*pi/1024;
    }
    near(oblique.perimeter,perimeter);
}

void pair(){
    Assembly a;
    a.parts.resize(2);a.parts[0].name="A";a.parts[1].name="B";a.parts[1].offset={100,80,0};
    const auto b=rebuild(a);
    const auto all=sectionAt(a,b,"Z",5);
    const auto isolated=sectionAt(a,b,"Z",5,2);
    check(all.parts.size()==2&&isolated.parts.size()==1&&isolated.parts[0].id==2,"Incorrect scope.");
    near(isolated.center.x,100);near(isolated.center.y,80);
    near(all.center.x,50);near(all.center.y,40);
    near(all.area,8000);near(all.perimeter,520);
    near(all.iuu,2*isolated.iuu+8000*40*40);
    near(all.ivv,2*isolated.ivv+8000*50*50);
    near(all.iuv,8000*50*40);
    a.parts[1].offset={};
    const auto overlap=sectionAt(a,rebuild(a),"Z",5);
    near(overlap.area,8000);near(overlap.iuu,2*isolated.iuu);

    // Even when parallel-axis terms dwarf the centroidal terms, the
    // moment around the line joining two equal disks is independent of pitch.
    for(auto& c:a.parts){
        c=preset(Kind::Cylinder);c.shape.length=1;c.shape.bore=0;
    }
    a.parts[0].offset={1.e6,1.e6,0};
    a.parts[1].offset={-1.e6,-1.e6,0};
    const auto far=sectionAt(a,rebuild(a),"Z",5);
    near(far.iMin,pi/32,1.e-9);
}

void milled(){
    const auto a=machiningDemo();
    const auto b=rebuild(a);
    const auto low=sectionAt(a,b,"Z",6,1);
    const auto high=sectionAt(a,b,"Z",14,1);
    const double blank=120*78-4*pi*16;
    near(low.area,blank-36*12-36*pi);
    near(high.area,blank-72*44);
    near(low.perimeter,2*(120+78)+4*8*pi+2*36+12*pi);
    near(high.perimeter,2*(120+78)+4*8*pi+2*(72+44));
    checkLoops(low);checkLoops(high);
    int arcs=0;
    for(const auto& loop:low.parts[0].loops)for(const auto& e:loop.edges)
        if(e.type==SectionEdge::Arc){
            ++arcs;near(e.radius,6);near(e.sweep,-180);
        }
    check(arcs==2,"Missing round ends of slot.");
    const auto floor=sectionAt(a,b,"Z",11,1);
    near(floor.area,low.area);near(floor.perimeter,low.perimeter);
    const auto all=sectionAt(a,b,"Z",6);
    check(all.parts.size()==5,"Missing bolt sections.");
    near(all.area,low.area+4*pi*9);
    near(low.area*11+high.area*5,b.local[0]->volume);
}
}

int main(){
    try{
        rectangular();ring();pair();milled();
        std::cout<<"Solid section checks passed.\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
