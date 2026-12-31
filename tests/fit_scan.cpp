#include "adapters/FitScan.h"
#include "adapters/Parameters.h"
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>

namespace {
using namespace zx;
void check(bool yes,std::source_location loc=std::source_location::current()){
    if(!yes)throw std::runtime_error("Cylinder fit scan failed at line "+std::to_string(loc.line()));
}
void near(QJsonValue v,double want,std::source_location loc=std::source_location::current()){
    check(v.isDouble()&&std::abs(v.toDouble()-want)<1.e-7,loc);
}
template<class F> void reject(F fn,std::source_location loc=std::source_location::current()){
    try{fn();}
    catch(const std::runtime_error&){return;}
    check(false,loc);
}
QJsonObject at(const QJsonObject& report,int index=0){
    return report["pairs"].toArray().at(index).toObject();
}

void demos(){
    const auto a=parametersDemo();
    const auto b=rebuild(a);
    const auto report=scanFits(a,b);
    near(report["pairCount"],8);
    near(report["skippedCylinders"],0);
    const auto primary=at(report);
    near(primary["holeId"],2);near(primary["shaftId"],1);
    near(primary["holeDiameterMm"],24.3);near(primary["shaftDiameterMm"],24);
    near(primary["diametralMm"],.3);near(primary["radialMm"],.15);
    near(primary["axisOffsetMm"],0);near(primary["overlapMm"],32);
    near(primary["holeCenter"].toArray().at(2),16);
    near(primary["shaftCenter"].toArray().at(2),16);
    check(primary["holeName"]==a.parts[1].name&&primary["shaftName"]==a.parts[0].name);
    near(scanFits(a,b,2)["pairCount"],7);
    near(scanFits(a,b,0,1)["pairCount"],2);
    near(scanFits(a,b,1,2)["pairCount"],0);
    const auto washer=at(scanFits(a,b,3,1));
    check(washer==at(report,7));near(washer["overlapMm"],4);
    near(washer["holeCenter"].toArray().at(2),34);
    near(washer["radialMm"],.15);

    QTemporaryDir tmp;
    check(tmp.isValid());
    Assembly imported;
    for(int id:{1,2}){
        const auto path=tmp.filePath(QString("part%1.step").arg(id));
        writeStep(*b.world.at(id-1),std::filesystem::path(path.toStdU16String()));
        imported.parts.push_back(embedStep(path));
    }
    const auto read=scanFits(imported,rebuild(imported));
    near(read["pairCount"],1);
    for(auto key:{"holeDiameterMm","shaftDiameterMm","overlapMm","radialMm"})
        near(at(read)[key],primary[key].toDouble());

    const auto flange=flangeDemo();
    const auto parts=rebuild(flange);
    near(scanFits(flange,parts)["pairCount"],20);
    const auto bolt=at(scanFits(flange,parts,1,4));
    near(bolt["holeDiameterMm"],9);near(bolt["shaftDiameterMm"],8);
    near(bolt["radialMm"],.5);near(bolt["overlapMm"],10);
    const auto stage=stageDemo();
    const auto s=scanFits(stage,rebuild(stage));
    near(s["pairCount"],4);near(s["skippedCylinders"],20); // Rounded corners.
}

Geometry cylinder(double diameter,double length,double bore=0){
    Feature f;f.kind=Kind::Cylinder;f.length=diameter;f.height=length;f.bore=bore;
    return makeFeature(f);
}
QJsonObject scan(const Geometry& a,const Geometry& b){
    Assembly assembly;assembly.parts.resize(2);
    Build model;model.world={std::make_shared<Geometry>(a),std::make_shared<Geometry>(b)};
    return scanFits(assembly,model);
}
void spans(){
    const auto bore=cylinder(40,20,20);
    const auto shaft=cylinder(19.8,12);
    const auto moved=placed(shaft,Pose{{.03,.04,16}});
    const auto pair=at(scan(bore,moved));
    near(pair["axisOffsetMm"],.05);near(pair["radialMm"],.05);
    near(pair["overlapMm"],4);
    near(pair["holeCenter"].toArray().at(2),18);
    near(pair["shaftCenter"].toArray().at(2),18);
    near(pair["shaftCenter"].toArray().at(0),.03);
    // Rotate both components into the Y direction and translate together.
    const Pose frame{{32,4,8},{1,0,0,0,0,-1,0,1,0}};
    const auto rotated=at(scan(placed(bore,frame),placed(moved,frame)));
    near(rotated["holeCenter"].toArray().at(1),-14);
    near(rotated["overlapMm"],4);near(rotated["axisOffsetMm"],.05);
    const auto reversed=placed(shaft,Pose{{.03,.04,28},{1,0,0,0,-1,0,0,0,-1}});
    near(at(scan(bore,reversed))["overlapMm"],4);
    near(at(scan(bore,reversed))["radialMm"],.05);
    near(scan(bore,placed(shaft,Pose{{0,0,20}}))["pairCount"],0);
    near(scan(bore,placed(shaft,Pose{{0,0,-13}}))["pairCount"],0);
    near(scan(bore,placed(shaft,frame))["pairCount"],0);
    near(scan(bore,placed(shaft,Pose{{3,0,0}}))["pairCount"],0);
    near(scan(bore,cylinder(12,12))["pairCount"],0);
    near(scan(shaft,shaft)["pairCount"],0);
    near(at(scan(bore,cylinder(20.3,12)))["radialMm"],-.15);
    near(at(scan(bore,cylinder(20,12)))["radialMm"],0);
    // Drilling across the ring leaves a full-UV cylindrical support but
    // interrupts the bearing band. Reject that face rather than its bore size.
    const auto drill=placed(cylinder(4,60),Pose{{0,30,10},{1,0,0,0,0,-1,0,1,0}});
    const auto cut=booleanResult(bore,drill,"cut");
    const auto interrupted=scan(cut,shaft);
    near(interrupted["pairCount"],0);
    check(interrupted["skippedCylinders"].toInt()>0);
}
void validation(){
    const auto a=parametersDemo();
    auto b=rebuild(a);
    reject([&]{scanFits(a,b,-1);});
    reject([&]{scanFits(a,b,0,10);});
    reject([&]{scanFits(a,b,1,1);});
    reject([&]{scanFits(a,{});});
    b.world.front().reset();
    reject([&]{scanFits(a,b);});
    near(scanFits(a,b,2,4)["pairCount"],1);
    auto large=cylinder(20,10);large.faces=16385;
    reject([&]{scan(large,large);});
    Assembly repeated;
    repeated.parts.resize(66);
    Build model;
    model.world.assign(33,std::make_shared<Geometry>(cylinder(40,10,20)));
    model.world.resize(66,std::make_shared<Geometry>(cylinder(20,10)));
    reject([&]{scanFits(repeated,model);});
}
}
int main(){
    try{demos();spans();validation();return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
