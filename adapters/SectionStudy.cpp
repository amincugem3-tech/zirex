#include "SectionStudy.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
using Json=QJsonObject;
QJsonArray uv(Vec p){return {p.x,p.y};}

Json measures(const Section& plane,double area,double perimeter,Vec c,double iuu,double ivv,double iuv){
    Json result{{"areaMm2",area},{"perimeterMm",perimeter},{"iUUMm4",iuu},{"iVVMm4",ivv},{"iUVMm4",iuv}};
    if(area>0){
        result["centroidUVmm"]=uv(c);
        const auto d=plane.offset;
        if(plane.axis=="X")result["centroidMm"]=QJsonArray{d,c.x,c.y};
        else if(plane.axis=="Y")result["centroidMm"]=QJsonArray{c.y,d,c.x};
        else result["centroidMm"]=QJsonArray{c.x,c.y,d};
    }else{
        result["centroidUVmm"]=QJsonValue::Null;
        result["centroidMm"]=QJsonValue::Null;
    }
    return result;
}

Json totals(const Section& s){
    auto r=measures(s,s.area,s.perimeter,s.center,s.iuu,s.ivv,s.iuv);
    int regions=0,holes=0;
    for(const auto& part:s.parts){
        regions+=part.regions;
        for(const auto& loop:part.loops)if(loop.hole)++holes;
    }
    r["regions"]=regions;r["holes"]=holes;
    r["components"]=int(s.parts.size());
    r["empty"]=s.parts.empty();
    r["offsetMm"]=s.offset;
    r["iMinMm4"]=s.iMin;r["iMaxMm4"]=s.iMax;
    // Principal axes are unoriented lines. Report the minimum axis from U towards V.
    if(s.iMax-s.iMin>1.e-9*s.iMax)
        r["minAxisDeg"]=std::atan2(2*s.iuv,s.ivv-s.iuu)*90./std::numbers::pi_v<double>;
    else r["minAxisDeg"]=QJsonValue::Null;
    return r;
}

Json edgeJson(const SectionEdge& edge){
    using E=SectionEdge;
    if(edge.points.empty())throw std::runtime_error("Missing boundary geometry.");
    switch(edge.type){
    case E::Line:
        return {{"type","line"},{"from",uv(edge.points.front())},{"to",uv(edge.points.back())}};
    case E::Circle: case E::Arc:
        return {{"type",edge.type==E::Circle?"circle":"arc"},{"center",uv(edge.center)},
                {"radius",edge.radius},{"startDeg",edge.start},{"sweepDeg",edge.sweep}};
    case E::Polyline:{
        QJsonArray vertices;
        for(const auto& p:edge.points)vertices.append(uv(p));
        return {{"type","polyline"},{"vertices",vertices}};
    }}
    throw std::runtime_error("Unsupported boundary type.");
}

void save(const QString& path,const QByteArray& data){
    QSaveFile out(path);
    if(!out.open(QIODevice::WriteOnly)||out.write(data)!=data.size()||!out.commit())
        throw std::runtime_error("Cannot save the section report.");
}
}

Assembly sectionSource(const QString& path){
    auto ext=QFileInfo(path).suffix().toLower();
    if(ext=="zasm")return loadAssembly(path);
    Assembly a;
    if(ext=="step"||ext=="stp")a.parts.push_back(embedStep(path));
    else if(ext=="zirex"){
        // A standalone part uses the corner of the XY bounding box as its
        // origin. Assembly presets instead place that box around (0,0).
        auto component=fromProject(path);
        const auto& f=component.shape;
        component.offset={f.length/2,(f.kind==Kind::Cylinder?f.length:f.width)/2,0};
        a.parts.push_back(std::move(component));
    }
    else throw std::runtime_error("Select a .zasm, .zirex, .step or .stp model.");
    return a;
}

QJsonObject sectionJson(const Section& s){return sectionResult(s,false);}

QJsonObject sectionResult(const Section& s,bool contours){
    auto r=totals(s);
    r["axis"]=s.axis;r["uAxis"]=s.uAxis;r["vAxis"]=s.vAxis;r["selectedId"]=s.selected;
    r["aggregation"]="sum of components, including overlaps";
    r["momentConvention"]="centroidal Iuu=integral(v^2), Ivv=integral(u^2), Iuv=integral(u*v)";
    QJsonArray parts;
    int budget=60000;
    for(const auto& p:s.parts){
        auto part=measures(s,p.area,p.perimeter,p.center,p.iuu,p.ivv,p.iuv);
        part["id"]=p.id;part["name"]=p.name;
        part["regions"]=p.regions;
        int holes=0;
        QJsonArray loops;
        for(const auto& loop:p.loops){
            if(loop.hole)++holes;
            if(!contours)continue;
            QJsonArray edges;
            for(const auto& e:loop.edges){
                budget-=e.type==SectionEdge::Polyline?int(e.points.size()):3;
                if(budget<0)throw std::runtime_error("Contour response too large. Request one component or export DXF.");
                edges.append(edgeJson(e));
            }
            loops.append(Json{{"hole",loop.hole},{"edges",edges}});
        }
        part["holes"]=holes;
        if(contours)part["contours"]=loops;
        parts.append(part);
    }
    r["parts"]=parts;
    return r;
}

void exportSection(const Section& s,const QString& path){
    auto ext=QFileInfo(path).suffix().toLower();
    if(ext=="json"){save(path,QJsonDocument(sectionResult(s,true)).toJson());return;}
    if(s.parts.empty())throw std::runtime_error("This plane cuts no material. Choose another offset.");
    if(ext=="dxf")writeSectionDxf(s,path);
    else if(ext=="svg")writeSectionSvg(s,path);
    else if(ext=="csv")writeSectionCsv(s,path);
    else throw std::runtime_error("Use .svg, .dxf, .csv or .json for a section.");
}

QJsonObject sectionStudy(const Assembly& a,const Build& b,const QString& axis,int id,int samples){
    if(samples<2||samples>61)throw std::runtime_error("Use 2 to 61 sections.");
    const auto [low,high]=sectionRange(b,axis,id);
    if(!std::isfinite(high-low)||high<=low)throw std::runtime_error("Empty section range.");
    const double step=(high-low)/samples;
    double reference=0,estimated=0;
    for(size_t i=0;i<b.world.size();++i)
        if(id==0||id==int(i+1))reference+=b.world[i]->volume;
    if(!(reference>0))throw std::runtime_error("A positive reference volume is required.");
    QJsonArray rows;
    Json result{{"axis",axis},{"selectedId",id},{"samples",samples},{"lowMm",low},{"highMm",high},
                {"stepMm",step},{"method","equal-width midpoint samples"},
                {"aggregation","sum of components, including overlaps"}};
    int occupied=0,small=-1,large=-1;
    double minArea=std::numeric_limits<double>::infinity(),maxArea=0;
    for(int i=0;i<samples;++i){
        // Midpoints avoid the two outer caps. Narrow features can lie between samples.
        double offset=std::lerp(low,high,(i+.5)/samples);
        Section s;
        try{s=sectionAt(a,b,axis,offset,id);}
        catch(const std::exception& e){
            throw std::runtime_error(QString("Section %1 at %2 mm: %3").arg(i+1).arg(offset,0,'g',14)
                                     .arg(QString::fromUtf8(e.what())).toStdString());
        }
        if(i==0){result["uAxis"]=s.uAxis;result["vAxis"]=s.vAxis;}
        Json row=totals(s);row["sample"]=i+1;
        rows.append(row);
        estimated+=step*s.area;
        if(s.area>0){
            ++occupied;
            if(s.area<minArea){minArea=s.area;small=i;}
            if(s.area>maxArea){maxArea=s.area;large=i;}
        }
    }
    result["rows"]=rows;result["occupied"]=occupied;
    result["minOccupiedSample"]=small>=0?QJsonValue(small+1):QJsonValue(QJsonValue::Null);
    result["maxAreaSample"]=large>=0?QJsonValue(large+1):QJsonValue(QJsonValue::Null);
    result["estimatedVolumeMm3"]=estimated;result["referenceVolumeMm3"]=reference;
    result["volumeErrorPercent"]=100*(estimated-reference)/reference;
    result["sampledOnly"]=true;
    return result;
}

void exportSectionStudy(const QJsonObject& report,const QString& path){
    const auto ext=QFileInfo(path).suffix().toLower();
    if(ext=="json"){save(path,QJsonDocument(report).toJson());return;}
    if(ext!="csv")throw std::runtime_error("Choose .csv or .json for a section study.");
    QByteArray data="\xef\xbb\xbf" "Axis,Component (0 all),Sample,Offset mm,U,V,Parts,Regions,Holes,Area mm2,"
                    "Perimeter mm,Centroid U mm,Centroid V mm,Iuu mm4,Ivv mm4,Iuv mm4,Imin mm4,Imax mm4,Minimum axis deg\r\n";
    for(auto entry:report["rows"].toArray()){
        const auto row=entry.toObject();
        auto value=[](QJsonValue x){return x.isDouble()?QString::number(x.toDouble(),'g',16):QString{};};
        auto center=row["centroidUVmm"].toArray();
        QStringList fields{report["axis"].toString(),value(report["selectedId"]),value(row["sample"]),
            value(row["offsetMm"]),report["uAxis"].toString(),report["vAxis"].toString(),value(row["components"]),
            value(row["regions"]),value(row["holes"]),value(row["areaMm2"]),value(row["perimeterMm"]),
            value(center.at(0)),value(center.at(1)),value(row["iUUMm4"]),value(row["iVVMm4"]),
            value(row["iUVMm4"]),value(row["iMinMm4"]),value(row["iMaxMm4"]),value(row["minAxisDeg"])};
        data+=fields.join(',').toUtf8()+"\r\n";
    }
    save(path,data);
}
}
