#include "adapters/FaceChanges.h"
#include "adapters/HousingDemo.h"
#include "adapters/Variants.h"
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

namespace {
using namespace zx;
void check(bool pass,std::source_location loc=std::source_location::current()){
    if(!pass)throw std::runtime_error("Face comparison failed at line "+std::to_string(loc.line()));
}
void near(QJsonValue v,double want,std::source_location loc=std::source_location::current()){
    check(v.isDouble()&&std::abs(v.toDouble()-want)<1.e-7,loc);
}
template<class F> void reject(F fn,std::source_location loc=std::source_location::current()){
    try{fn();}
    catch(const std::runtime_error&){return;}
    check(false,loc);
}

void housing(){
    const auto demo=housingDemo();
    const auto variant=applyVariant(demo,QJsonArray{QJsonObject{{"name","wall"},{"value",3}}});
    const auto a=rebuild(demo).world.at(0),b=rebuild(variant).world.at(0);
    auto changes=faceChanges(*a,*b,.1);
    near(changes["matchedCount"],15);
    near(changes["unsupportedBefore"],11); // Conical transitions.
    near(changes["unmatchedAfter"],11);
    near(changes["outsideCount"],1);
    const auto first=changes["rows"].toArray().at(0).toObject();
    check(first["type"]=="Cylinder"&&first["cylinderSide"]=="outer"&&first["outside"]==true);
    near(first["beforeMm"],52);
    near(first["afterMm"],54);
    near(first["deltaMm"],2);
    near(first["offsetMm"],0);
    updateFaceTolerance(changes,2);
    near(changes["outsideCount"],0);
    check(changes["rows"].toArray().at(0).toObject()["outside"]==false);
    updateFaceTolerance(changes,.1);
    check(changes==faceChanges(*a,*b,.1));

    QTemporaryDir tmp;
    check(tmp.isValid());
    const auto file=std::filesystem::path(tmp.filePath("housing.step").toStdU16String());
    writeStep(*b,file);
    const auto imported=readStep(file);
    near(faceChanges(*b,imported,0)["outsideCount"],0);
    const auto reverse=faceChanges(imported,*a,.1);
    near(reverse["outsideCount"],1);
    near(reverse["rows"].toArray().at(0).toObject()["deltaMm"],-2);
}

void planes(){
    const auto a=makeFeature(Feature{});
    const auto b=placed(a,Pose{{0,0,3}});
    const auto d=faceChanges(a,b,0);
    near(d["matchedCount"],6);
    near(d["outsideCount"],2);
    bool top=false,bottom=false;
    for(const auto& item:d["rows"].toArray()){
        const auto row=item.toObject();
        near(row["offsetMm"],0);
        if(!row["outside"].toBool())continue;
        if(row["deltaMm"].toDouble()>0){
            near(row["beforeMm"],10);near(row["afterMm"],13);top=true;
        }else{
            near(row["beforeMm"],0);near(row["afterMm"],-3);bottom=true;
        }
    }
    check(top&&bottom);
}

void cylinders(){
    Feature f;
    f.kind=Kind::Cylinder;
    f.length=20;
    const auto shaft=makeFeature(f);
    // Reverse the axis while retaining its normal direction as a line.
    const auto moved=placed(shaft,Pose{{3,4,10},{1,0,0,0,-1,0,0,0,-1}});
    auto d=faceChanges(shaft,moved,4.99);
    near(d["outsideCount"],1);
    auto side=d["rows"].toArray().at(0).toObject();
    near(side["deltaMm"],0);
    near(side["offsetMm"],5);
    updateFaceTolerance(d,5);
    near(d["outsideCount"],0);
    const auto tilted=placed(shaft,Pose{{},{1,0,0,0,0,-1,0,1,0}});
    near(faceChanges(shaft,tilted,0)["matchedCount"],0);

    Feature plate;
    plate.count=1;
    plate.diameter=20;
    // Do not match the shaft to the coaxial inside wall of a drilled plate.
    near(faceChanges(shaft,makeFeature(plate),0)["matchedCount"],0);
    const auto other=placed(shaft,Pose{{50,0,0}});
    const auto ab=compound({&shaft,&other}),ba=compound({&other,&shaft});
    d=faceChanges(ab,ba,0);
    near(d["outsideCount"],0);near(d["matchedCount"],6);
    for(const auto& item:d["rows"].toArray()){
        const auto row=item.toObject();
        near(std::abs(row["beforeFace"].toInt()-row["afterFace"].toInt()),3);
    }
    // Equally plausible alternatives must not be resolved by iteration order.
    const auto repeated=compound({&shaft,&shaft});
    d=faceChanges(shaft,repeated,0);
    near(d["matchedCount"],0);near(d["ambiguousBefore"],3);near(d["ambiguousAfter"],6);
    check(d["unmatchedBeforeIds"].toArray()==QJsonArray{1,2,3});
    near(faceChanges(repeated,shaft,0)["matchedCount"],0);
}

void validation(){
    auto a=makeFeature(Feature{});
    reject([&]{faceChanges(a,{},.01);});
    reject([&]{faceChanges(a,a,-.01);});
    reject([&]{faceChanges(a,a,std::numeric_limits<double>::quiet_NaN());});
    auto report=faceChanges(a,a,0);
    reject([&]{updateFaceTolerance(report,1.e8+1);});
    a.faces=faceChangeLimit+1;
    reject([&]{faceChanges(a,a,0);});
}
}
int main(){
    try{housing();planes();cylinders();validation();return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
