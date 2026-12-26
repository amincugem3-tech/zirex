#include "ports/Mechanics.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace {
using namespace zx;
constexpr double pi=std::numbers::pi_v<double>;
double disk(double d){return pi*d*d/4;}
void check(bool valid,const char* why){if(!valid)throw std::runtime_error(why);}
void near(double actual,double expected){
    if(!(std::abs(actual-expected)<=std::max(1.,std::abs(expected))*1.e-8))
        throw std::runtime_error("Expected "+std::to_string(expected)+", got "+std::to_string(actual));
}
template<class F> void reject(F fn,const std::string& key={}){
    try{fn();}
    catch(const std::runtime_error& e){
        check(std::string(e.what()).find(key)!=std::string::npos,"Error omitted the failing cut key.");
        return;
    }
    throw std::runtime_error("Invalid machining operation accepted.");
}

void volumes(){
    Feature f;
    auto stock=makeFeature(f);
    f.cuts={{"Mount",CutKind::Hole,-26,0,8},
            {"Recess",CutKind::Pocket,0,0,12,20,4,31},
            {"Adjust",CutKind::Slot,26,0,6,18,0,-33}};
    const auto body=makeFeature(f);
    check(body.valid&&body.solids==1,"Expected a single machined body.");
    near(body.volume,40000-disk(8)*10-12*20*4-((18-6)*6+disk(6))*10);
    near(body.high.z,10);
    near(body.low.z,0);
    const auto n=stock.triangles.size();
    near(mill(stock,f.cuts).volume,body.volume);
    near(stock.volume,40000);
    check(stock.triangles.size()==n,"Milling altered the source preview.");
    for(auto& c:f.cuts)c.suppressed=true;
    near(makeFeature(f).volume,40000);
    check(mill(stock,f.cuts).solid==stock.solid,"Suppressed operations changed the blank.");

    f.kind=Kind::Sketch;
    f.points={{10,5},{50,5},{50,35},{10,35}};
    f.cuts={{"Channel",CutKind::Slot,30,20,8,24,3,90}};
    const auto sketch=makeFeature(f);
    near(sketch.volume,40*30*10-(16*8+disk(8))*3);
    near(sketch.low.x,10);
    near(sketch.high.y,35);
}

void replay(){
    Feature f;
    // The second depth starts from the original stock, so it only removes
    // an additional 3 mm beneath the floor of the first pocket.
    f.cuts={{"Floor",CutKind::Pocket,0,0,16,20,4},{"Drill",CutKind::Hole,0,0,6,20,7}};
    near(makeFeature(f).volume,40000-16*20*4-disk(6)*3);
    f.cuts[1].depth=2;
    reject([&]{makeFeature(f);},"Drill");
    std::reverse(f.cuts.begin(),f.cuts.end());
    near(makeFeature(f).volume,40000-16*20*4);
    f.cuts[1].suppressed=true;
    f.height=3;
    near(makeFeature(f).volume,80*50*3-disk(6)*2);
    f.cuts[1].suppressed=false;
    reject([&]{makeFeature(f);},"Floor");
    f.cuts.clear();
    f.count=1;f.diameter=8;
    f.cuts={{"Pilot",CutKind::Hole,0,0,6}};
    reject([&]{makeFeature(f);},"Pilot");
    f.cuts[0].width=12;
    near(makeFeature(f).volume,(80*50-disk(12))*3);
}

void placement(){
    for(auto kind:{CutKind::Slot,CutKind::Pocket}){
        Feature f;
        const double x=4,y=-2;
        f.cuts={{"Rotate",kind,x,y,6,20,0,30},
                {"Probe",CutKind::Hole,x+7*std::cos(pi/6),y+7*std::sin(pi/6),2}};
        // The probe lies inside the rotated end. Mirroring its Y coordinate
        // puts it outside the recess and it can cut fresh stock.
        reject([&]{makeFeature(f);},"Probe");
        f.cuts[1].y=y-7*std::sin(pi/6);
        const auto area=kind==CutKind::Slot?14*6+disk(6):20*6;
        near(makeFeature(f).volume,40000-(area+disk(2))*10);
    }
    Feature f;
    f.cuts={{"Far",CutKind::Hole,500,0,3}};
    reject([&]{makeFeature(f);},"Far");
    f.cuts={{"Split",CutKind::Slot,0,0,5,70,0,90}};
    reject([&]{makeFeature(f);},"Split");
    f.cuts={{"All",CutKind::Pocket,0,0,90,90}};
    reject([&]{makeFeature(f);},"All");
    f.cuts={{"Full",CutKind::Hole,0,0,6,20,10}};
    reject([&]{makeFeature(f);},"Full");
}

void limits(){
    CutFeature c{"Pilot"};
    auto invalid=[&](CutFeature bad){reject([&]{validateCuts({bad});});};
    for(auto key:{"","2bad","key with space","key.dot","الف","0123456789","x12345678901234567890123456789012"}){
        auto bad=c;bad.key=key;invalid(bad);
    }
    for(double n:{-1.,0.01,10001.,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}){
        auto bad=c;bad.width=n;invalid(bad);
        bad=c;bad.length=n;invalid(bad);
        bad=c;bad.depth=n;invalid(bad);
    }
    auto bad=c;bad.x=-10001;invalid(bad);
    bad=c;bad.y=std::numeric_limits<double>::infinity();invalid(bad);
    bad=c;bad.angle=5;invalid(bad);
    bad=c;bad.kind=CutKind::Slot;bad.length=bad.width;invalid(bad);
    bad=c;bad.kind=CutKind::Pocket;bad.angle=361;invalid(bad);
    bad=c;bad.suppressed=true;
    reject([&]{validateCuts({c,bad});},"Pilot");
    std::vector<CutFeature> list;
    for(int i=0;i<32;++i)list.push_back({"_Hole"+std::to_string(i)});
    validateCuts(list);
    list.push_back(c);
    reject([&]{validateCuts(list);});
    reject([&]{mill({},{});});
}
}

int main(){
    try{volumes();replay();placement();limits();}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Ordered machining checks passed.\n";
}
