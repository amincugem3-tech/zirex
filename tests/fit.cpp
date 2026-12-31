#include "adapters/Fit.h"
#include "adapters/Parameters.h"
#include <QTemporaryDir>
#include <QFile>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <source_location>

namespace {
using namespace zx;
using Json=QJsonObject;
void check(bool yes,std::source_location loc=std::source_location::current()){
    if(!yes)throw std::runtime_error("Shaft fit test failed at line "+std::to_string(loc.line()));
}
void near(QJsonValue v,double want,std::source_location loc=std::source_location::current()){
    check(v.isDouble()&&std::abs(v.toDouble()-want)<1.e-9,loc);
}
template<class F> void reject(F f){
    try{f();}catch(const std::runtime_error&){return;}
    throw std::runtime_error("An invalid fit request was accepted.");
}
void test(){
    auto a=parametersDemo();
    const auto b=rebuild(a);
    const Json settings{{"holeLowUm",-20},{"holeHighUm",20},{"shaftLowUm",-10},{"shaftHighUm",10},
                        {"holePpmK",23},{"shaftPpmK",12},{"holeDeltaC",20},{"shaftDeltaC",80},
                        {"requiredRadialMm",.13}};
    const Json request{{"holeId",2},{"holeFace",7},{"shaftId",1},{"shaftFace",2},{"settings",settings}};
    auto r=fitReport(a,b,request);
    near(r["minRadialMm"],.1290596);near(r["maxRadialMm"],.1590784);
    near(r["nominalRadialMm"],.15);near(r["operatingRadialMm"],.144069);
    near(r["minDiametralMm"],.2581192);near(r["marginMm"],-.0009404);
    near(r["requiredBoreIncreaseUm"],1.8808/1.00046);
    near(r["crossingFraction"],.005/.0059404);
    check(r["fit"]=="clearance"&&!r["meetsRequirement"].toBool());
    auto rows=r["sweep"].toArray();check(rows.size()==21);
    for(int i=0;i<21;++i){
        auto row=rows.at(i).toObject();
        near(row["minRadialMm"],.135-.0059404*i/20);
        check(row["meetsRequirement"].toBool()==(i<=16));
    }
    const Json pair{{"holeDiameterMm",24},{"shaftDiameterMm",24},{"axisOffsetMm",0}};
    auto contact=evaluateFit(pair);
    check(contact["fit"]=="contact"&&contact["meetsSweepRequirement"].toBool());
    check(contact["crossingFraction"].isNull());
    auto transition=evaluateFit(pair,{{"shaftLowUm",-10},{"shaftHighUm",10}});
    check(transition["fit"]=="transition");
    near(transition["minRadialMm"],-.005);near(transition["maxRadialMm"],.005);
    auto off=pair;off["axisOffsetMm"]=.01;
    auto press=evaluateFit(off);
    near(press["maxDiametralMm"],0);near(press["maxRadialMm"],-.01);
    check(press["fit"]=="interference");
    // A passing hot state can still fail the room-temperature requirement.
    auto hot=evaluateFit(off,{{"holePpmK",20},{"holeDeltaC",100}});
    check(hot["meetsRequirement"].toBool()&&!hot["meetsSweepRequirement"].toBool());
    near(hot["requiredBoreIncreaseUm"],20);
    near(hot["crossingFraction"],.01/.024);
    auto cold=evaluateFit(pair,{{"shaftPpmK",20},{"shaftDeltaC",-100},{"requiredRadialMm",.024}});
    check(cold["meetsRequirement"].toBool());
    near(cold["crossingFraction"],1);
    auto wider=pair;
    wider["holeDiameterMm"]=24.3+r["requiredBoreIncreaseUm"].toDouble()/1000;
    auto corrected=evaluateFit(wider,settings);
    check(corrected["meetsSweepRequirement"].toBool());near(corrected["requiredBoreIncreaseUm"],0);
    for(const Json invalid:{Json{{"holeLowUm",5}},Json{{"shaftHighUm",-4}},Json{{"shaftLowUm",-24000}},
                            Json{{"holeDeltaC",1001}},Json{{"holePpmK",501}},Json{{"w",1}},
                            Json{{"shaftDeltaC","80"}},Json{{"requiredRadialMm",-1}}}){
        reject([&]{evaluateFit(pair,invalid);});
    }
    auto bad=request;bad["settings"]="invalid";
    reject([&]{fitReport(a,b,bad);});
    bad=request;bad["holeFace"]=6;reject([&]{fitReport(a,b,bad);});
    QTemporaryDir tmp;check(tmp.isValid());
    exportFit(r,tmp.filePath("r.csv"));
    QFile f(tmp.filePath("r.csv"));check(f.open(QIODevice::ReadOnly));
    check(f.readAll().count('\n')==22);
    reject([&]{exportFit(scanFits(a,b),tmp.filePath("scan.csv"));});
    reject([&]{exportFit(r,tmp.filePath("r.step"));});
}
}
int main(){
    try{test();return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
