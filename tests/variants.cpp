#include "adapters/Parameters.h"
#include "adapters/Variants.h"
#include <QFile>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
using namespace zx;
void check(bool valid,const char* why) {
    if(!valid)throw std::runtime_error(why);
}
void near(double value,double target) {
    if(!(std::abs(value-target)<1.e-5))
        throw std::runtime_error(std::to_string(value)+" differs from "+std::to_string(target));
}
template<class Fn>void reject(Fn fn) {
    try{fn();}
    catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid variant request succeeded.");
}
QJsonObject input(const QString& name,double value) {
    return {{"name",name},{"value",value}};
}
QJsonObject variant(const QString& label,const QString& name,double value) {
    return {{"name",label},{"values",QJsonArray{input(name,value)}}};
}
double parameter(const QJsonObject& row,const QString& name) {
    for(auto item:row["parameters"].toArray()){
        auto p=item.toObject();
        if(p["name"]==name&&p["value"].isDouble())return p["value"].toDouble();
    }
    throw std::runtime_error("Missing resolved parameter.");
}

void checkCsv(const QJsonObject& report) {
    QTemporaryDir tmp;
    check(tmp.isValid(),"No temporary directory.");
    QFile file(tmp.filePath("طرح.csv"));
    writeVariantsCsv(file.fileName(),report);
    check(file.open(QIODevice::ReadOnly),"Cannot read variant CSV.");
    auto data=file.readAll();
    check(data.startsWith("\xEF\xBB\xBF"),"Missing UTF-8 BOM.");
    auto csv=QString::fromUtf8(data).trimmed();
    auto header=csv.section('\n',0,0);
    for(auto column:{"Name","Status","shaft_d","clearance","span","bore_d","Error"})
        check(header.contains(column),"Missing CSV header.");
    check(csv.count('\n')==4,"Lost a variant row in CSV.");
    check(csv.contains("\"'=press,\"\"tight\"\"\""),"Unsafe or unescaped CSV label.");
    check(csv.contains("آزاد")&&csv.contains("Invalid span"),"Lost variant labels.");
    check(csv.contains("Interference")&&csv.contains("Contact")&&csv.contains("Clearance"),
          "Missing pair results in CSV.");
}

void sweep() {
    const auto source=parametersDemo();
    const QJsonArray variants{
        variant("=press,\"tight\"","clearance",-.1),
        variant("Invalid span","span",1),
        variant("Line fit","clearance",0),
        variant("آزاد","clearance",.1)
    };
    const auto report=evaluateVariants(source,variants,1,2);
    const auto rows=report["rows"].toArray();
    check(rows.size()==4&&report["complete"]==false&&report["succeeded"]==3&&report["failed"]==1,
          "Incorrect partial study summary.");
    const auto invalid=rows.at(1).toObject();
    check(invalid["ok"]==false&&!invalid["error"].toString().isEmpty()
          &&!invalid.contains("massG")&&!invalid.contains("pair"),"Invalid geometry leaked results.");

    double previousMass=0;
    for(int i:{0,2,3}){
        const auto row=rows.at(i).toObject();
        const auto expected=variants.at(i).toObject();
        const auto gap=expected["values"].toArray().at(0).toObject()["value"].toDouble();
        check(row["ok"]==true&&row["name"]==expected["name"],"Wrong variant or unexpected error.");
        near(parameter(row,"bore_d"),24+2*gap);
        near(parameter(row,"span"),32);
        const auto pair=row["pair"].toObject();
        check(pair["a"]==1&&pair["b"]==2,"Wrong measured pair.");
        check(pair["state"]==(gap<0?"Interference":gap==0?"Contact":"Clearance"),"Wrong mechanical fit.");
        near(pair["gapMm"].toDouble(-1),gap>0?gap:0);
        // Only the 32 mm housing overlaps the straight shaft, excluding the thrust washer.
        near(pair["overlapMm3"].toDouble(-1),gap<0?std::numbers::pi*(144-11.9*11.9)*32:0);
        const double mass=row["massG"].toDouble();
        check(mass>0&&(!previousMass||mass<previousMass),"A larger bore should remove material.");
        previousMass=mass;
    }
    checkCsv(report);
    near(source.parts[1].shape.bore,24.3);
}

void application() {
    const auto source=parametersDemo();
    const QJsonArray edits{input("shaft_d",30),input("span",42)};
    auto candidate=applyVariant(source,edits);
    near(candidate.parts[0].shape.length,30);
    near(candidate.parts[1].shape.bore,30.3);
    near(candidate.parts[2].shape.bore,30.3);
    near(source.parts[0].shape.length,24);
    auto model=rebuild(candidate);
    near(model.poses[2].origin.z,42);
    const QJsonObject wide{{"name","Wide"},{"values",edits}};
    auto study=evaluateVariants(source,{wide});
    const auto row=study["rows"].toArray().at(0).toObject();
    check(study["complete"]==true&&!row.contains("pair"),"Unexpected unrequested measurement.");
    near(row["massG"].toDouble(),model.mass);
    reject([&]{applyVariant(source,{input("bore_d",18)});});
    reject([&]{applyVariant(source,{input("missing",18)});});
    reject([&]{applyVariant(source,{input("span",20),input("span",35)});});
    reject([&]{evaluateVariants(source,{wide,wide});});
    reject([&]{evaluateVariants(source,{wide},1,1);});
    reject([&]{evaluateVariants(source,{wide},1,99);});
}
}

int main() {
    try {
        sweep();application();
        std::cout<<"Assembly variant checks passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
