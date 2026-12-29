#include "Draft.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <stdexcept>

namespace zx {
namespace {
double review(const DraftStats& s){
    return s.area>0?100*((s.areas[2]+s.areas[3])/s.area):0;
}
QJsonObject summary(const DraftStats& s){
    return {{"triangles",s.count},{"areaMm2",s.area},
        {"positiveMm2",s.areas[0]},{"negativeMm2",s.areas[1]},
        {"shallowMm2",s.areas[2]},{"blockedMm2",s.areas[3]},
        {"reviewPercent",review(s)},
        {"minAngleDeg",s.count?QJsonValue(s.minAngle):QJsonValue::Null},
        {"maxAngleDeg",s.count?QJsonValue(s.maxAngle):QJsonValue::Null}};
}
QByteArray number(double v){return QByteArray::number(v,'g',16);}
}

QJsonObject draftFace(const DraftAnalysis& analysis,int face){
    if(face<1||face>int(analysis.faces.size()))throw std::runtime_error("Choose an existing face.");
    const auto& s=analysis.faces.at(face-1);
    auto row=summary(s);
    row["face"]=face;
    if(s.sampleBlocker)row["sampleBlocker"]=s.sampleBlocker;
    return row;
}

QJsonObject draftReport(const DraftAnalysis& analysis,int id,const QString& name,bool includeFaces){
    const auto d=analysis.direction;
    auto report=summary(analysis.total);
    report["id"]=id;
    report["name"]=name;
    report["direction"]=QJsonArray{d.x,d.y,d.z};
    report["minDeg"]=analysis.threshold;
    report["facetNormalCount"]=analysis.facetNormalCount;
    report["method"]="Two-sided draft with B-rep normals at UV centroids where available, facet normals otherwise. Mesh areas. One self-occlusion ray per non-shallow triangle centroid. "
                     "Surface estimates for screening only. Other components are excluded.";
    report["faceCount"]=int(analysis.faces.size());
    if(includeFaces){
        QJsonArray rows;
        for(int i=1;i<=int(analysis.faces.size());++i)rows.append(draftFace(analysis,i));
        report["faces"]=rows;
    }
    return report;
}

void exportDraft(const DraftAnalysis& analysis,int id,const QString& name,const QString& path){
    const auto format=QFileInfo(path).suffix().toLower();
    if(format!="csv"&&format!="json")throw std::runtime_error("Choose a .csv or .json draft report.");
    QSaveFile file(path);
    if(!file.open(QFile::WriteOnly))throw std::runtime_error("Cannot open the draft report for writing.");
    auto write=[&](const QByteArray& data){
        if(file.write(data)!=data.size())throw std::runtime_error("Cannot write the full draft report.");
    };
    if(format=="json"){
        write(QJsonDocument(draftReport(analysis,id,name)).toJson(QJsonDocument::Compact));
    }else{
        // Only numeric fields. Keep user-supplied names out of spreadsheet formulas.
        write("id,dirX,dirY,dirZ,minDeg,face,triangles,areaMm2,positiveMm2,negativeMm2,shallowMm2,blockedMm2,reviewPercent,minAngleDeg,maxAngleDeg,sampleBlocker\r\n");
        auto d=analysis.direction;
        auto prefix=QByteArray::number(id)+','+number(d.x)+','+number(d.y)+','+number(d.z)+','+number(analysis.threshold)+',';
        int index=0;
        for(const auto& face:analysis.faces){
            auto row=prefix+QByteArray::number(++index)+','+QByteArray::number(face.count)+','+number(face.area);
            for(double area:face.areas)row+=','+number(area);
            row+=','+number(review(face))+',';
            if(face.count)row+=number(face.minAngle)+','+number(face.maxAngle);
            else row+=',';
            row+=',';
            if(face.sampleBlocker)row+=QByteArray::number(face.sampleBlocker);
            write(row+"\r\n");
        }
    }
    if(!file.commit())throw std::runtime_error("Could not save the draft report.");
}
}
