#include "adapters/FitStudy.h"
#include "adapters/Parameters.h"
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

namespace {
using namespace zx;
using Json=QJsonObject;
void check(bool yes,std::source_location loc=std::source_location::current()){
    if(!yes)throw std::runtime_error("Fit study check failed at line "+std::to_string(loc.line()));
}
void near(QJsonValue v,double want,std::source_location loc=std::source_location::current()){
    check(v.isDouble()&&std::abs(v.toDouble()-want)<1.e-9,loc);
}
template<class F> void reject(F fn,std::source_location loc=std::source_location::current()){
    try{fn();}
    catch(const std::runtime_error&){return;}
    check(false,loc);
}
const Json settings{{"holeLowUm",-20},{"holeHighUm",20},{"shaftLowUm",-10},{"shaftHighUm",10},
                    {"holePpmK",23},{"shaftPpmK",12},{"holeDeltaC",20},{"shaftDeltaC",80},
                    {"requiredRadialMm",.13},{"maximumRadialMm",.18},{"boreStepUm",2}};
const Json request{{"holeId",2},{"shaftId",1},{"parameter","clearance"},
                   {"values",QJsonArray{.155,.156,.157,.158,.159,.160}},{"settings",settings}};

void comparison(){
    const auto a=parametersDemo();
    const auto r=fitStudy(a,request);
    near(r["baseValue"],.15);near(r["base"].toObject()["holeDiameterMm"],24.3);
    check(r["complete"]==true&&r["eligibleCount"]==3&&r["failed"]==0&&r["succeeded"]==6);
    check(r["nearestIndex"]==3&&r["balancedIndex"]==4);
    const auto rows=r["rows"].toArray();
    check(rows.size()==6);
    for(int i=0;i<6;++i){
        const auto row=rows[i].toObject();
        check(row["ok"]==true&&row["index"]==i+1);
        check(row["scanComplete"]==true&&row["interferences"]==0&&row["errors"]==0&&row["pairs"]==36);
        check(row["eligible"].toBool()==(i>=2&&i<=4));
        const auto h=24.31+.002*i;
        const auto lo=((h-.020)-24.01*1.00096)/2;
        const auto hi=((h+.020)*1.00046-23.99)/2;
        near(row["holeDiameterMm"],h);near(row["shaftDiameterMm"],24);
        near(row["minRadialMm"],lo);near(row["maxRadialMm"],hi);
        near(row["lowerMarginMm"],lo-.13);near(row["upperMarginMm"],.18-hi);
        near(row["worstMarginMm"],std::min(lo-.13,.18-hi));
        check(row["massG"].toDouble()>0.);
    }
    const auto result=fitStudyCandidate(a,request,4);
    near(result.parts[1].shape.bore,24.316);near(result.parts[2].shape.bore,24.316);
    near(result.parameters[1].value,.158);
    near(a.parts[1].shape.bore,24.3);near(a.parameters[1].value,.15);
    reject([&]{fitStudyCandidate(a,request,1);});
    reject([&]{fitStudyCandidate(a,request,7);});
    reject([&]{fitStudyCandidate(a,request,0);});
}

void incomplete(){
    const auto a=parametersDemo();
    auto req=request;
    req["values"]=QJsonArray{.155,-100.,4.,.159}; // invalid diameter, then no eligible cylinder pair
    const auto r=fitStudy(a,req);
    check(r["complete"]==false&&r["failed"]==2&&r["succeeded"]==2);
    check(r["eligibleCount"]==1&&r["nearestIndex"]==4&&r["balancedIndex"]==4);
    const auto rows=r["rows"].toArray();
    for(int i:{1,2}){
        const auto row=rows[i].toObject();
        check(row["ok"]==false&&row["eligible"]==false&&!row["error"].toString().isEmpty());
        reject([&]{fitStudyCandidate(a,req,i+1);});
    }
    near(rows[3].toObject()["holeDiameterMm"],24.318);
    QTemporaryDir tmp;check(tmp.isValid());
    QFile csv(tmp.filePath("study.csv")),json(tmp.filePath("study.json"));
    exportFitStudy(r,csv.fileName());exportFitStudy(r,json.fileName());
    check(json.open(QIODevice::ReadOnly)&&QJsonDocument::fromJson(json.readAll()).object()==r);
    check(csv.open(QIODevice::ReadOnly));
    const auto lines=csv.readAll().trimmed().split('\n');
    check(lines.size()==5);
    const auto keys=lines[0].trimmed().split(',');
    for(auto key:{"massG","worstMarginMm","scanComplete","balancedIndex","eligible","error"})check(keys.contains(key));
    check(lines[2].split(',').at(keys.indexOf("worstMarginMm")).isEmpty());
    check(lines[4].split(',').at(keys.indexOf("eligible"))=="true");
    reject([&]{exportFitStudy(r,tmp.filePath("study.zasm"));});
    reject([&]{exportFitStudy({},csv.fileName());});
}

// Keep a simple second test assembly so ambiguity, collisions and ties
// can be exercised independently of the nine-part educational example.
Assembly shoulder(double d){
    Assembly a;
    auto shaft=preset(Kind::Shaft);
    shaft.shape.height=10;shaft.shape.length=24;shaft.shape.rise=10;
    shaft.bindings={{"hub","shoulder"}};
    auto sleeve=preset(Kind::Cylinder);
    sleeve.shape.length=36;sleeve.shape.bore=24.3;sleeve.shape.height=20;
    a.parts={shaft,sleeve};
    a.parameters={{"shoulder",d,{}}};
    updateParameters(a);
    return a;
}
void identityAndRanking(){
    auto a=shoulder(16);
    Json req{{"holeId",2},{"shaftId",1},{"parameter","shoulder"},
             {"settings",Json{{"maximumRadialMm",.2}}},{"values",QJsonArray{14.,17.,15.,22.,24.}}};
    auto r=fitStudy(a,req);
    // First three have identical gaps. 17 and 15 are equally close.
    check(r["nearestIndex"]==2&&r["balancedIndex"]==2);
    check(r["eligibleCount"]==3&&r["failed"]==2);
    const auto rows=r["rows"].toArray();
    check(rows[3].toObject()["error"].toString().contains("Ambiguous"));
    check(rows[4].toObject()["error"].toString().contains("face IDs"));
    reject([&]{fitStudy(shoulder(22),req);});
    reject([&]{fitStudyCandidate(a,req,4);});
    // A third, unrelated component clashes with the shaft. Nominal
    // interference must disqualify an otherwise passing thermal pair.
    auto blocker=preset(Kind::Cylinder);
    blocker.shape.length=8;blocker.shape.height=12;blocker.shape.bore=0;
    a.parts.push_back(blocker);
    req["values"]=QJsonArray{17.};
    r=fitStudy(a,req);
    const auto blocked=r["rows"].toArray().first().toObject();
    check(blocked["ok"]==true&&blocked["meetsWindow"]==true&&blocked["eligible"]==false);
    check(blocked["interferences"].toInt()>0&&!blocked["firstInterference"].toObject().isEmpty());
    check(r["nearestIndex"].isNull()&&r["balancedIndex"].isNull()&&r["eligibleCount"]==0);
    reject([&]{fitStudyCandidate(a,req,1);});
}
void invalid(){
    const auto a=parametersDemo();
    QJsonArray many;
    for(int i=0;i<17;++i)many.append(i);
    for(const Json& item:{Json{{"holeId",1}},Json{{"shaftId",0}},Json{{"holeId",2.5}},
                         Json{{"shaftId",10}},Json{{"parameter","bore_d"}},Json{{"parameter","missing"}},
                         Json{{"settings",Json{}}},Json{{"settings",Json{{"maximumRadialMm",.1},{"requiredRadialMm",.2}}}},
                         Json{{"values",many}},Json{{"values",QJsonArray{}}},Json{{"values",QJsonArray{.1,.1}}},
                         Json{{"values",QJsonArray{.1,".2"}}},Json{{"values",QJsonArray{true}}},
                         Json{{"values",QJsonArray{std::numeric_limits<double>::infinity()}}}}){
        auto bad=request;
        bad[item.begin().key()]=item.begin().value();
        reject([&]{fitStudy(a,bad);});
    }
}
}
int main(){
    try{comparison();incomplete();identityAndRanking();invalid();return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
