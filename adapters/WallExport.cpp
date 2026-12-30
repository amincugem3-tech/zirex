#include "Wall.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <stdexcept>
#include <algorithm>

namespace zx {
namespace {
QJsonArray point(Vec p){return {p.x,p.y,p.z};}

QJsonObject summary(const WallAnalysis& analysis,const WallStats& s,int face){
    const auto covered=s.areas[0]+s.areas[1]+s.areas[2];
    auto share=[&](double area)->QJsonValue{
        if(s.area<=0)return QJsonValue::Null;
        return std::clamp(100*(area/s.area),0.,100.);
    };
    QJsonObject row{{"triangles",s.count},{"measured",s.measured},{"areaMm2",s.area},
        {"thinMm2",s.areas[0]},{"inRangeMm2",s.areas[1]},{"thickMm2",s.areas[2]},
        {"unresolvedMm2",s.areas[3]},{"thinPercent",share(s.areas[0])},
        {"coveragePercent",share(s.measured==s.count?s.area:covered)},{"minMm",QJsonValue::Null},
        {"maxMm",QJsonValue::Null},{"meanMm",QJsonValue::Null},{"thinnest",QJsonValue::Null}};
    if(face)row["face"]=face;
    if(s.measured>0&&covered>0){
        row["minMm"]=s.minMm;
        row["maxMm"]=s.maxMm;
        row["meanMm"]=s.weightedSum/covered;
        // The global minimum is also the minimum in its own source face.
        if(!face){
            for(int i=0;i<int(analysis.faces.size());++i){
                if(analysis.faces[i].thinnest==s.thinnest){face=i+1;break;}
            }
        }
        if(!face)throw std::runtime_error("Missing face for the minimum wall sample.");
        const auto& sample=analysis.samples.at(s.thinnest);
        row["thinnest"]=QJsonObject{{"face",face},{"opposite",sample.opposite},
            {"from",point(sample.from)},{"to",point(sample.to)},{"distanceMm",sample.distance}};
    }
    return row;
}
QByteArray number(double v){return QByteArray::number(v,'g',17);}
}

QJsonObject wallFace(const WallAnalysis& analysis,int face){
    if(face<1||face>int(analysis.faces.size()))throw std::runtime_error("Choose an existing face.");
    return summary(analysis,analysis.faces[face-1],face);
}
QJsonObject wallReport(const WallAnalysis& analysis,int id,const QString& name,bool includeFaces){
    auto report=summary(analysis,analysis.total,0);
    report["id"]=id;
    report["name"]=name;
    report["lowerMm"]=analysis.lower;
    report["upperMm"]=analysis.upper;
    report["faceCount"]=int(analysis.faces.size());
    report["facetNormalCount"]=analysis.facetNormalCount;
    report["mode"]=analysis.surface?"surface":"mesh";
    report["method"]=analysis.surface?
        "One inward normal per valid UV triangle centre on the trimmed CAD surface. "
        "Only the first exit within 45 degrees of the outward normal is measured. "
        "Uncertain intersections remain unresolved. Surface shares use mesh areas. "
        "Extrema and mean are sampled, not global. Coordinates are world mm.":
        "One inward ray per triangle centre. Only the first hit on this component is considered. "
                     "Hits within 45 degrees of the exit normal count as measured. Mesh area estimates. "
                     "Percentages use total surface area. Mean and extrema use measured samples only. "
                     "Sampling can miss thin features. Coordinates are world mm.";
    if(includeFaces){
        QJsonArray rows;
        for(int i=1;i<=int(analysis.faces.size());++i)rows.append(wallFace(analysis,i));
        report["faces"]=rows;
    }
    return report;
}

void exportWall(const WallAnalysis& analysis,int id,const QString& name,const QString& path){
    const auto format=QFileInfo(path).suffix().toLower();
    if(format!="csv"&&format!="json")throw std::runtime_error("Choose a .csv or .json wall report.");
    QSaveFile file(path);
    if(!file.open(QFile::WriteOnly))throw std::runtime_error("Cannot open the wall report for writing.");
    auto write=[&](const QByteArray& data){
        if(file.write(data)!=data.size())throw std::runtime_error("Cannot write the full wall report.");
    };
    if(format=="json"){
        // Stream face rows to avoid materializing a second copy of a large model.
        auto header=QJsonDocument(wallReport(analysis,id,name,false)).toJson(QJsonDocument::Compact);
        header.chop(1);
        write(header+",\"faces\":[");
        for(int i=1;i<=int(analysis.faces.size());++i){
            if(i>1)write(",");
            write(QJsonDocument(wallFace(analysis,i)).toJson(QJsonDocument::Compact));
        }
        write("]}");
    }else{
        // No names or user-supplied text in spreadsheet cells. Unknowns stay blank.
        write("id,lowerMm,upperMm,face,triangles,measured,areaMm2,thinMm2,inRangeMm2,thickMm2,unresolvedMm2,"
              "thinPercent,coveragePercent,minMm,maxMm,meanMm,opposite,fromX,fromY,fromZ,toX,toY,toZ,mode\r\n");
        const auto prefix=QByteArray::number(id)+','+number(analysis.lower)+','+number(analysis.upper);
        for(int i=1;i<=int(analysis.faces.size());++i){
            const auto stats=wallFace(analysis,i);
            QByteArray row=prefix;
            auto cell=[&](QJsonValue value){
                row+=',';
                if(value.isDouble())row+=number(value.toDouble());
            };
            for(auto key:{"face","triangles","measured","areaMm2","thinMm2","inRangeMm2","thickMm2",
                          "unresolvedMm2","thinPercent","coveragePercent","minMm","maxMm","meanMm"})
                cell(stats[key]);
            const auto sample=stats["thinnest"].toObject();
            cell(sample["opposite"]);
            for(auto end:{"from","to"}){
                const auto p=sample[end].toArray();
                for(int axis=0;axis<3;++axis)cell(p.at(axis));
            }
            write(row+(analysis.surface?",surface\r\n":",mesh\r\n"));
        }
    }
    if(!file.commit())throw std::runtime_error("Could not save the wall report.");
}
}
