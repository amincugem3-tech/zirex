#include "adapters/Delta.h"
#include "adapters/HousingDemo.h"
#include "adapters/Variants.h"
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <source_location>
#include <stdexcept>

namespace {
using namespace zx;
void check(bool pass,std::source_location loc=std::source_location::current()){
    if(!pass)throw std::runtime_error("Revision comparison test failed at line "+std::to_string(loc.line()));
}
void near(QJsonValue v,double want,std::source_location loc=std::source_location::current()){
    check(v.isDouble()&&std::abs(v.toDouble()-want)<1.e-6,loc);
}
template<class F> void reject(F fn,std::source_location loc=std::source_location::current()){
    try{fn();}
    catch(const std::runtime_error&){return;}
    check(false,loc);
}
Body plate(int holes=0){
    Feature f;f.count=holes;
    return std::make_shared<Geometry>(makeFeature(f));
}

void volumes(){
    const auto a=plate();
    for(const auto& b:{a,plate()}){
        auto d=compareBodies(a,b,0);
        check(!d.added&&!d.removed&&d.common&&d.report["relation"]=="equal");
        near(d.report["changedMm3"],0);
        near(d.report["commonMm3"],40000);
    }
    const auto holes=plate(2);
    // One edit can produce multiple disconnected solid regions.
    const auto cut=compareBodies(a,holes,.1);
    check(cut.removed&&cut.removed->solids==2&&!cut.added&&cut.common);
    check(cut.report["relation"]=="removed");
    near(cut.report["removedMm3"],320*std::numbers::pi);
    near(cut.report["netMm3"],-320*std::numbers::pi);
    near(cut.report["commonMm3"],holes->volume);
    const auto fill=compareBodies(holes,a,.1);
    check(fill.added&&!fill.removed&&fill.common&&fill.report["relation"]=="added");
    near(fill.report["addedMm3"],cut.removed->volume);

    auto shift=[&](double x){return std::make_shared<Geometry>(placed(*a,Pose{{x,0,0}}));};
    // This movement is within the drawing tolerance but still changes material.
    auto moved=compareBodies(a,shift(1),5);
    check(moved.removed&&moved.added&&moved.common&&moved.report["relation"]=="mixed");
    near(moved.report["netMm3"],0);near(moved.report["changedMm3"],1000);
    near(moved.removed->volume,500);near(moved.added->volume,500);
    near(moved.common->volume,39500);
    near(moved.removed->low.x,-40);near(moved.added->low.x,40);
    near(moved.report["changes"].toObject()["outsideCount"],0);
    setDeltaTolerance(moved.report,.05);
    near(moved.report["changes"].toObject()["outsideCount"],2);
    near(moved.report["changedMm3"],1000);
    for(double dx:{80.,200.}){
        auto d=compareBodies(a,shift(dx),.05);
        check(d.added&&d.removed&&!d.common&&d.report["relation"]=="separate");
        near(d.report["commonMm3"],0);near(d.report["changedMm3"],80000);
    }
}

void housing(){
    const auto a=housingDemo();
    const auto b=applyVariant(a,QJsonArray{QJsonObject{{"name","wall"},{"value",3}}});
    const auto before=rebuild(a).world[0],after=rebuild(b).world[0];
    QTemporaryDir tmp;
    check(tmp.isValid());
    const auto path=tmp.filePath("housing.step").toStdString();
    writeStep(*after,path);
    const auto imported=std::make_shared<Geometry>(readStep(path));
    for(auto other:{after,Body(imported)}){
        auto d=compareBodies(before,other,.05);
        check(d.added&&!d.removed&&d.common);
        near(d.report["addedMm3"],3497.63982099663);
        near(d.report["commonMm3"],before->volume);
        near(d.report["changes"].toObject()["outsideCount"],1);
        setDeltaTolerance(d.report,2);
        near(d.report["changes"].toObject()["outsideCount"],0);
        near(d.report["toleranceMm"],2);
    }
}

void exports(){
    QTemporaryDir tmp;
    check(tmp.isValid());
    const auto a=plate();
    auto report=compareBodies(a,plate(2),.1).report;
    report["beforeName"]="=SUM(10,20)";
    report["beforeId"]=1;report["afterId"]=2;
    auto read=[&](QString suffix){
        QFile f(tmp.filePath("delta."+suffix));
        exportDelta(report,f.fileName());check(f.open(QIODevice::ReadOnly));
        return f.readAll();
    };
    check(QJsonDocument::fromJson(read("json")).object()==report);
    const auto csv=read("csv");
    check(!csv.contains("=SUM")&&csv.contains("\r\n1,2,world,removed,"));
    check(csv.count('\n')==1+report["changes"].toObject()["matchedCount"].toInt());
    reject([&]{read("txt");});
    report=compareBodies(a,std::make_shared<Geometry>(placed(*a,Pose{{1000,0,0}})),0).report;
    check(read("csv").count('\n')==2); // summary even when there are no matched faces
}

void invalid(){
    const auto a=plate();
    auto r=compareBodies(a,a,0).report;
    const auto saved=r;
    for(double t:{-1.,1.e9,std::numeric_limits<double>::quiet_NaN()}){
        reject([&]{compareBodies(a,a,t);});
        reject([&]{setDeltaTolerance(r,t);});
        check(r==saved);
    }
    reject([&]{compareBodies({},a,0);});
    reject([&]{compareBodies(a,std::make_shared<Geometry>(),0);});
    auto group=std::make_shared<Geometry>(compound({a.get(),a.get()}));
    reject([&]{compareBodies(a,group,0);});
    auto corrupt=std::make_shared<Geometry>(*a);
    corrupt->volume*=2;
    reject([&]{compareBodies(a,corrupt,0);});
}
}
int main(){
    try{volumes();housing();exports();invalid();return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
