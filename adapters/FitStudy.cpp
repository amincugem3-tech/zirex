#include "FitStudy.h"
#include "Clash.h"
#include "FitWindow.h"
#include "Variants.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace zx {
namespace {
using Json=QJsonObject;
constexpr double epsilon=1.e-10; // mm, consistent with the thermal limits
void require(bool ok,const char* why){
    if(!ok)throw std::runtime_error(why);
}

Json uniquePair(const Assembly& a,const Build& b,int hole,int shaft){
    const auto pairs=scanFits(a,b,hole,shaft)["pairs"].toArray();
    require(!pairs.isEmpty(),"No matching bore and shaft in these components.");
    require(pairs.size()==1,"Ambiguous fit. Choose components with one matching pair of cylindrical faces.");
    return pairs.first().toObject();
}

// Only reuse immutable geometry, never parameter values from a previous row.
// The same validation path is used for preview, export and applying a choice.
struct Study {
    const Assembly& source;
    int hole,shaft;
    QString parameter;
    QJsonArray values;
    double initial;
    Build cache;
    Json base,settings;

    Study(const Assembly& a,const Json& req)
        :source(a),hole(req["holeId"].toInt()),shaft(req["shaftId"].toInt()),
         parameter(req["parameter"].toString()),values(req["values"].toArray()){
        require(hole>0&&shaft>0&&hole!=shaft&&std::max(hole,shaft)<=int(a.parts.size()),
                "Choose distinct bore and shaft component IDs.");
        require(req["settings"].isObject(),"Expected thermal window settings.");
        const auto it=std::find_if(a.parameters.begin(),a.parameters.end(),
                                   [&](const Parameter& p){return p.name==parameter;});
        require(it!=a.parameters.end()&&it->expression.isEmpty(),"Choose an editable input parameter.");
        initial=it->value;
        require(values.size()>=1&&values.size()<=16,"Use 1 to 16 distinct parameter values in mm.");
        for(int i=0;i<values.size();++i){
            const auto v=values.at(i);
            require(v.isDouble()&&std::isfinite(v.toDouble()),"Parameter values must be finite numbers.");
            for(int j=0;j<i;++j)
                require(v.toDouble()!=values.at(j).toDouble(),"Use distinct parameter values.");
        }
        cache=rebuild(source);
        base=evaluateFitWindow(uniquePair(source,cache,hole,shaft),req["settings"].toObject());
        base["massG"]=cache.mass;
        settings=base["settings"].toObject();
    }

    Assembly evaluate(int index,Json& row){
        require(index>=1&&index<=values.size(),"Choose an existing one-based study index.");
        const auto value=values.at(index-1).toDouble();
        row={{"index",index},{"value",value},{"changeMm",value-initial},{"ok",false},{"eligible",false}};
        auto copy=applyVariant(source,QJsonArray{Json{{"name",parameter},{"value",value}}});
        cache=rebuild(copy,&cache);
        const auto pair=uniquePair(copy,cache,hole,shaft);
        require(pair["holeFace"]==base.value("holeFace")&&pair["shaftFace"]==base.value("shaftFace"),
                "Cylindrical face IDs changed. Inspect the new pair separately.");
        const auto fit=evaluateFitWindow(pair,settings);
        for(auto key:{"holeFace","shaftFace","holeDiameterMm","shaftDiameterMm","axisOffsetMm","overlapMm",
                      "minRadialMm","maxRadialMm","lowerMarginMm","upperMarginMm","lowerCorner","upperCorner",
                      "meetsWindow"})
            row[key]=fit[key];
        row["worstMarginMm"]=std::min(fit["lowerMarginMm"].toDouble(),fit["upperMarginMm"].toDouble());
        row["massG"]=cache.mass;
        const auto scan=scanAssembly(copy,cache,0.);
        for(auto key:{"interferences","contacts","pairs","checked","errors"})row[key]=scan[key];
        row["scanComplete"]=scan["complete"];
        // Keep the summary bounded even for a crowded assembly. Full pair
        // details are available from the standard nominal interference scan.
        for(const auto& item:scan["findings"].toArray()){
            const auto finding=item.toObject();
            if(finding["state"]=="Interference"){row["firstInterference"]=finding;break;}
        }
        require(scan["complete"].toBool()&&scan["errors"].toInt()==0,"Incomplete nominal interference scan.");
        row["ok"]=true;
        row["eligible"]=fit["meetsWindow"].toBool()&&scan["interferences"].toInt()==0;
        return copy;
    }
};

// First resolve the true maximum, then its tie group. A chain of almost
// equal margins cannot move the tolerance window as rows are traversed.
QJsonValue choose(const QJsonArray& rows,bool balanced,double best){
    QJsonValue result=QJsonValue::Null;
    double distance=std::numeric_limits<double>::infinity();
    for(const auto& item:rows){
        const auto row=item.toObject();
        if(!row["eligible"].toBool())continue;
        if(balanced&&row["worstMarginMm"].toDouble()<best-epsilon)continue;
        const auto delta=std::abs(row["changeMm"].toDouble());
        if(delta<distance-epsilon){
            result=row["index"];
            distance=delta;
        }
    }
    return result;
}

QByteArray cell(const QJsonValue& v){
    if(v.isBool())return v.toBool()?"true":"false";
    if(v.isDouble())return QByteArray::number(v.toDouble(),'g',17);
    if(!v.isString())return {};
    auto text=v.toString().replace('\r',' ').replace('\n',' ');
    const auto trimmed=text.trimmed();
    if(!trimmed.isEmpty()&&QString("=+-@").contains(trimmed.front()))text.prepend(QChar(39));
    return '"'+text.replace("\"","\"\"").toUtf8()+'"';
}
QByteArray studyCsv(const Json& report){
    const auto settings=report["settings"].toObject();
    const auto rows=report["rows"].toArray();
    QByteArray header,body;
    for(const auto& item:rows){
        const auto row=item.toObject();
        QByteArray line;
        auto put=[&](const Json& src,const char* key){
            if(body.isEmpty()){header+=key;header+=',';}
            line+=cell(src[key]);line+=',';
        };
        for(auto key:{"parameter","baseValue","holeId","shaftId","nearestIndex","balancedIndex"})put(report,key);
        for(auto key:{"index","value","changeMm","ok","eligible","holeFace","shaftFace","holeDiameterMm",
                      "shaftDiameterMm","axisOffsetMm","overlapMm","minRadialMm","maxRadialMm","lowerMarginMm",
                      "upperMarginMm","worstMarginMm","meetsWindow","massG","scanComplete","pairs","checked",
                      "interferences","contacts","errors","error"})put(row,key);
        for(auto key:{"requiredRadialMm","maximumRadialMm","holeLowUm","holeHighUm","shaftLowUm","shaftHighUm",
                      "holePpmK","shaftPpmK","holeStartC","holeDeltaC","shaftStartC","shaftDeltaC","boreStepUm"})
            put(settings,key);
        line.chop(1);
        body+=line+"\r\n";
    }
    header.chop(1);
    return header+"\r\n"+body;
}
}

QJsonObject fitStudy(const Assembly& source,const Json& request){
    Study study(source,request);
    QJsonArray rows;
    int failed=0,eligible=0;
    double best=-std::numeric_limits<double>::infinity();
    for(int index=1;index<=study.values.size();++index){
        Json row;
        try{
            study.evaluate(index,row);
            if(row.value("eligible").toBool()){
                ++eligible;
                best=std::max(best,row.value("worstMarginMm").toDouble());
            }
        }catch(const std::exception& e){
            ++failed;
            row["error"]=QString::fromUtf8(e.what()).left(2048);
        }
        rows.append(row);
    }
    return {{"parameter",study.parameter},{"baseValue",study.initial},{"holeId",study.hole},{"shaftId",study.shaft},
            {"holeFace",study.base.value("holeFace")},{"shaftFace",study.base.value("shaftFace")},
            {"base",study.base},{"settings",study.settings},{"rows",rows},{"complete",failed==0},
            {"succeeded",int(rows.size())-failed},{"failed",failed},{"eligibleCount",eligible},
            {"nearestIndex",choose(rows,false,best)},{"balancedIndex",choose(rows,true,best)}};
}

Assembly fitStudyCandidate(const Assembly& source,const Json& request,int index){
    Study study(source,request);
    Json row;
    auto copy=study.evaluate(index,row);
    require(row.value("meetsWindow").toBool(),"This design falls outside the thermal clearance limits.");
    require(row.value("eligible").toBool(),"This design has nominal assembly interference.");
    return copy;
}

void exportFitStudy(const Json& report,const QString& path){
    require(report.contains("eligibleCount")&&!report["rows"].toArray().isEmpty(),"Expected a fit study report.");
    const auto ext=QFileInfo(path).suffix().toLower();
    require(ext=="json"||ext=="csv","Choose a .csv or .json fit study report.");
    const auto bytes=ext=="csv"?studyCsv(report):QJsonDocument(report).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size()&&file.commit(),
            "Could not write fit study report.");
}
}
