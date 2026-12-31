#include "adapters/FitWindow.h"
#include "adapters/Parameters.h"
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>

namespace {
using namespace zx;
using Json=QJsonObject;
void check(bool yes,std::source_location loc=std::source_location::current()){
    if(!yes)throw std::runtime_error("Fit window test failed at line "+std::to_string(loc.line()));
}
void near(QJsonValue v,double want,std::source_location loc=std::source_location::current()){
    check(v.isDouble()&&std::abs(v.toDouble()-want)<1.e-9,loc);
}
template<class F> void reject(F f){
    try{f();}catch(const std::runtime_error&){return;}
    throw std::runtime_error("An invalid fit window was accepted.");
}
const Json pair{{"holeDiameterMm",24.3},{"shaftDiameterMm",24},{"axisOffsetMm",0}};
const Json settings{{"holeLowUm",-20},{"holeHighUm",20},{"shaftLowUm",-10},{"shaftHighUm",10},
                    {"holePpmK",23},{"shaftPpmK",12},{"holeDeltaC",20},{"shaftDeltaC",80},
                    {"requiredRadialMm",.13},{"maximumRadialMm",.18},{"boreStepUm",2}};

void assemblyWindow(){
    const auto a=parametersDemo();
    const auto b=rebuild(a);
    const Json request{{"holeId",2},{"holeFace",7},{"shaftId",1},{"shaftFace",2},{"settings",settings}};
    const auto r=fitWindowReport(a,b,request);
    const auto rows=r["corners"].toArray();
    check(rows.size()==4);
    near(rows[0].toObject()["minRadialMm"],.135);
    near(rows[1].toObject()["minRadialMm"],.1234752);
    near(rows[2].toObject()["maxRadialMm"],.1705936);
    near(rows[3].toObject()["minRadialMm"],.1290596);
    near(r["lowerCorner"],1);near(r["upperCorner"],2);
    near(r["lowerMarginMm"],-.0065248);near(r["upperMarginMm"],.0094064);
    near(r["minBoreChangeUm"],13.0496);near(r["maxBoreChangeUm"],18.8128/1.00046);
    near(r["minStepChangeUm"],14);near(r["maxStepChangeUm"],18);
    check(r["meetsWindow"]==false&&r["feasible"]==true&&r["stepFeasible"]==true);
    near(r["recommendedChangeUm"],14);
    near(r["recommendedDiameterMm"],24.314);
    near(r["recommendedMinRadialMm"],.1304752);
    near(r["recommendedMaxRadialMm"],.17759682);
    // Verify the proposed step against fresh evaluations. Just outside each
    // step boundary at least one of the four temperature combinations fails.
    for(int u=12;u<=20;u+=2){
        auto changed=pair;
        changed["holeDiameterMm"]=24.3+u/1000.;
        auto result=evaluateFitWindow(changed,settings);
        const bool passes=u>=14&&u<=18;
        check(result["meetsWindow"].toBool()==passes);
        if(passes)near(result["recommendedChangeUm"],0);
        else near(result["recommendedChangeUm"],u==12?2:-2);
    }
    auto bad=request;bad["settings"]="invalid";reject([&]{fitWindowReport(a,b,bad);});
    bad=request;bad["shaftFace"]=1;reject([&]{fitWindowReport(a,b,bad);});
    bad=request;bad.remove("holeId");reject([&]{fitWindowReport(a,b,bad);});

    QTemporaryDir tmp;check(tmp.isValid());
    QFile csv(tmp.filePath("window.csv")),json(tmp.filePath("window.json"));
    exportFitWindow(r,csv.fileName());exportFitWindow(r,json.fileName());
    check(json.open(QIODevice::ReadOnly)&&QJsonDocument::fromJson(json.readAll()).object()==r);
    check(csv.open(QIODevice::ReadOnly));
    const auto lines=csv.readAll().trimmed().split('\n');
    check(lines.size()==5);
    const auto header=lines.first().trimmed().split(',');
    check(header.contains("holeId")&&header.contains("boreStepUm")&&header.contains("maximumRadialMm"));
    check(header.contains("meetsWindow")&&header.contains("recommendedChangeUm"));
    for(int i=1;i<=4;++i){
        auto data=lines[i].trimmed().split(',');
        check(data.size()==header.size()&&data[header.indexOf("recommendedChangeUm")]=="14");
    }
    reject([&]{exportFitWindow(r,tmp.filePath("window.step"));});
    reject([&]{exportFitWindow(evaluateFit(pair),tmp.filePath("bad.csv"));});
}

void limits(){
    auto s=settings;
    s["maximumRadialMm"]=.175;
    auto r=evaluateFitWindow(pair,s);
    check(r["feasible"]==false&&r["stepFeasible"]==false);
    check(r["minBoreChangeUm"].toDouble()>r["maxBoreChangeUm"].toDouble());
    check(r["recommendedDiameterMm"].isNull()&&r["recommendedChangeUm"].isNull());
    s["maximumRadialMm"]=.1773; // a continuous interval between the 12 and 14 um steps
    r=evaluateFitWindow(pair,s);
    check(r["feasible"]==true&&r["stepFeasible"]==false&&r["recommendedChangeUm"].isNull());
    auto off=pair;off["axisOffsetMm"]=.01;
    r=evaluateFitWindow(off,{{"requiredRadialMm",.13},{"maximumRadialMm",.135},{"boreStepUm",3}});
    near(r["minRadialMm"],.14);near(r["maxRadialMm"],.14);
    near(r["minStepChangeUm"],-18);near(r["maxStepChangeUm"],-12);
    near(r["recommendedChangeUm"],-12);near(r["recommendedDiameterMm"],24.288);
    // Exact contacts are retained despite binary round-off. A degenerate
    // temperature rectangle still exports four rows in the documented order.
    r=evaluateFitWindow(pair,{{"requiredRadialMm",.151},{"maximumRadialMm",.151}});
    near(r["recommendedChangeUm"],2);
    check(r["corners"].toArray().size()==4);
    near(r["lowerCorner"],0);near(r["upperCorner"],0);
    near(r["settings"].toObject()["boreStepUm"],1);
    auto same=pair;same["holeDiameterMm"]=24;
    r=evaluateFitWindow(same,{{"maximumRadialMm",0}});
    check(r["meetsWindow"]==true&&r["stepFeasible"]==true);
    near(r["recommendedChangeUm"],0);
    s=settings;s["holeStartC"]=20;s["holeDeltaC"]=0;s["shaftStartC"]=80;s["shaftDeltaC"]=0;
    r=evaluateFitWindow(pair,s);
    near(r["lowerCorner"],2);near(r["upperCorner"],1);
    near(r["recommendedChangeUm"],14);
    s["holeStartC"]=-20;s["holePpmK"]=-23;s["shaftStartC"]=-80;s["shaftPpmK"]=-12;
    r=evaluateFitWindow(pair,s);
    near(r["minRadialMm"],.1234752);near(r["maxRadialMm"],.1705936);
    near(r["recommendedChangeUm"],14);
    // The diameter correction itself expands. Both endpoints share the
    // same non-reference temperature in this constant-temperature test.
    r=evaluateFitWindow(pair,{{"holeStartC",100},{"holeDeltaC",100},{"holePpmK",100},
                              {"requiredRadialMm",.2816},{"maximumRadialMm",.2816},{"boreStepUm",10}});
    near(r["minBoreChangeUm"],20);near(r["maxBoreChangeUm"],20);
    near(r["recommendedChangeUm"],20);
    reject([&]{evaluateFitWindow(pair,{});});
    for(const Json& invalid:{Json{{"maximumRadialMm",.12}},Json{{"maximumRadialMm",10001}},
                            Json{{"maximumRadialMm","0.18"}},Json{{"boreStepUm",0}},
                            Json{{"boreStepUm",.0009}},Json{{"boreStepUm",10001}},
                            Json{{"holeStartC",1001}},Json{{"shaftStartC",-1001}},
                            Json{{"holeStartC",true}},Json{{"shaftDeltaC",1001}},
                            Json{{"holeLowUm",30}},Json{{"typo",1}}}){
        auto bad=settings;
        for(auto it=invalid.begin();it!=invalid.end();++it)bad[it.key()]=it.value();
        reject([&]{evaluateFitWindow(pair,bad);});
    }
}
}
int main(){
    try{assemblyWindow();limits();return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
