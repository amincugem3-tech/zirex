#include "adapters/Caliper.h"
#include "adapters/HousingDemo.h"
#include "adapters/Variants.h"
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
void check(bool pass,std::source_location loc=std::source_location::current()){
    if(!pass)throw std::runtime_error("Caliper test failed at line "+std::to_string(loc.line()));
}
void near(QJsonValue v,double want,std::source_location loc=std::source_location::current()){
    check(v.isDouble()&&std::abs(v.toDouble()-want)<1e-7,loc);
}
template<class F> void reject(F fn,std::source_location loc=std::source_location::current()){
    try{fn();}
    catch(const std::runtime_error&){return;}
    check(false,loc);
}
void housing(){
    auto a=housingDemo();
    for(double wall:{2.,3.}){
        auto variant=applyVariant(a,QJsonArray{QJsonObject{{"name","wall"},{"value",wall}}});
        auto b=rebuild(variant);
        for(int face:{1,5,9,15,19,22,26}){
            const auto normal=describeFace(*b.world[0],face)["normal"].toArray();
            near(normal.at(2),(face==1||face==15)?-1.:1.);
        }
        auto rotated=placed(*b.world[0],Pose{{5,10,40},{1,0,0,0,0,-1,0,1,0}});
        near(describeFace(rotated,1)["normal"].toArray().at(1),1.);
        auto r=caliperReport(variant,b,1,12,1,24);
        near(r["distanceMm"],wall);
        near(r["faceA"].toObject()["diameterMm"],48+2*wall);
        near(r["faceB"].toObject()["diameterMm"],48);
        near(r["axisDistanceMm"],0);near(r["angleDeg"],0);
        check(r["faceA"].toObject()["type"]=="Cylinder");
        auto from=r["from"].toArray(),to=r["to"].toArray(),delta=r["deltaMm"].toArray();
        for(int i=0;i<3;i++)near(delta.at(i),to.at(i).toDouble()-from.at(i).toDouble());
        setCaliperTolerance(r,wall+.05,.05);check(r["withinTolerance"].toBool());
        near(r["deviationMm"],-.05);
        setCaliperTolerance(r,wall-.051,.05);check(r["withinTolerance"]==false);
        reject([&]{setCaliperTolerance(r,wall,-.01);});
        reject([&]{setCaliperTolerance(r,std::numeric_limits<double>::quiet_NaN(),.01);});
        reject([&]{caliperReport(variant,b,1,12,1,12);});
        reject([&]{caliperReport(variant,b,1,12,0,24);});
        reject([&]{caliperReport(variant,b,1,0,1,24);});
        reject([&]{describeFace(*b.world[0],27);});
    }
}
void cylinderAxes(){
    Feature f;f.kind=Kind::Cylinder;f.length=20;f.height=10;
    auto tube=makeFeature(f);
    int side=1;
    while(side<=tube.faces&&describeFace(tube,side)["type"]!="Cylinder")++side;
    check(side<=tube.faces);
    const auto offset=placed(tube,Pose{{25,0,0}});
    auto parallel=measureFaces(tube,side,offset,side);
    near(parallel["axisDistanceMm"],25);
    near(parallel["distanceMm"],5);
    near(parallel["angleDeg"],0);
    const auto skew=placed(tube,Pose{{25,0,0},{1,0,0,0,0,-1,0,1,0}});
    auto crossing=measureFaces(tube,side,skew,side);
    near(crossing["axisDistanceMm"],25);
    near(crossing["angleDeg"],90);
}
int plane(const Geometry& g,int axis,int sign){
    for(int id=1;id<=g.faces;++id){
        const auto row=describeFace(g,id);
        if(sign*row["normal"].toArray().at(axis).toDouble()>.999)return id;
    }
    throw std::runtime_error("Expected a plane.");
}
void planes(){
    Assembly a;
    Component part;
    part.name="=SUM(10,20)";
    a.parts={part,part};
    a.parts[1].offset={86,0,18};
    auto b=rebuild(a);
    const auto& base=*b.world[0];
    const int top=plane(base,2,1),bottom=plane(base,2,-1),left=plane(base,0,-1);
    auto r=caliperReport(a,b,1,top,2,bottom);
    near(r["distanceMm"],10); // 6 mm laterally and 8 vertically. Infinite planes give 8.
    near(r["angleDeg"],0);
    near(r["faceA"].toObject()["areaMm2"],4000);
    check(r["axisDistanceMm"].isNull()&&r["faceA"].toObject()["diameterMm"].isNull());
    const auto edge=measureFaces(base,top,base,left);
    near(edge["distanceMm"],0);near(edge["angleDeg"],90);
    setCaliperTolerance(r,10,0);
    check(r["withinTolerance"].toBool());
    QTemporaryDir tmp;
    check(tmp.isValid());
    for(QString ext:{"csv","json"}){
        QFile f(tmp.filePath("report."+ext));
        exportCaliper(r,f.fileName());check(f.open(QIODevice::ReadOnly));
        const auto bytes=f.readAll();
        if(ext=="csv"){
            check(!bytes.contains("=SUM")&&bytes.contains("deviationMm,withinTolerance"));
            check(bytes.count('\n')==2&&bytes.endsWith(",true\r\n"));
        }else check(QJsonDocument::fromJson(bytes).object()==r);
    }
    reject([&]{exportCaliper(r,tmp.filePath("report.txt"));});
    reject([&]{describeFace(Geometry{},1);});
    const auto rotated=placed(base,Pose{{5,10,40},{1,0,0,0,0,-1,0,1,0}});
    near(measureFaces(base,top,rotated,top)["angleDeg"],90);
}
}
int main(){
    try{housing();planes();cylinderAxes();return 0;}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
