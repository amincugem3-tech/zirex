#include "Fit.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
using Json=QJsonObject;
constexpr double epsilon=1.e-10; // only suppress round-off at a limit
void require(bool ok,const char* message){
    if(!ok)throw std::runtime_error(message);
}
double checked(const QJsonValue& value,double low,double high){
    const auto x=value.toDouble();
    require(value.isDouble()&&std::isfinite(x)&&x>=low&&x<=high,"Invalid fit setting or measurement.");
    return x;
}
struct Interval {
    double nominal,low,high,strain;
    double factor(double fraction) const{return 1+strain*fraction;}
};
Interval dimensions(const Json& pair,const QString& role,const Json& settings){
    const double d=checked(pair[role+"DiameterMm"],0.,1.e8);
    const double lo=checked(settings[role+"LowUm"],-100000,100000)/1000.;
    const double hi=checked(settings[role+"HighUm"],-100000,100000)/1000.;
    require(d>0&&lo<=hi&&d+lo>0,"For each diameter, require a positive minimum and low deviation <= high deviation.");
    const auto strain=checked(settings[role+"PpmK"],-100,500)*1.e-6*
                      checked(settings[role+"DeltaC"],-1000,1000);
    return {d,d+lo,d+hi,strain};
}
QString classification(double low,double high){
    if(low>epsilon)return "clearance";
    if(high< -epsilon)return "interference";
    if(low< -epsilon&&high>epsilon)return "transition";
    return "contact";
}
QByteArray sweepCsv(const Json& report){
    const auto settings=report["settings"].toObject();
    const auto rows=report["sweep"].toArray();
    require(rows.size()==21,"Only a fit analysis can be saved as CSV.");
    QByteArray header,bytes;
    for(const auto& item:rows){
        const auto row=item.toObject();
        QByteArray line;
        auto put=[&](const Json& src,const char* key){
            if(bytes.isEmpty()){header+=key;header+=',';}
            auto v=src[key];
            if(v.isBool())line+=v.toBool()?"true":"false";
            else if(v.isDouble())line+=QByteArray::number(v.toDouble(),'g',17);
            else throw std::runtime_error("Incomplete fit measurements.");
            line+=',';
        };
        for(auto key:{"holeId","holeFace","shaftId","shaftFace","holeDiameterMm","shaftDiameterMm",
                      "axisOffsetMm","overlapMm"})put(report,key);
        for(auto key:{"holeLowUm","holeHighUm","shaftLowUm","shaftHighUm","holePpmK","shaftPpmK",
                      "requiredRadialMm"})put(settings,key);
        for(auto key:{"fraction","holeDeltaC","shaftDeltaC","minRadialMm","maxRadialMm",
                      "marginMm","meetsRequirement"})put(row,key);
        line.chop(1);
        bytes+=line+"\r\n";
    }
    header.chop(1);
    return header+"\r\n"+bytes;
}
}

QJsonObject evaluateFit(const Json& pair,const Json& settings){
    Json s;
    for(auto key:{"holeLowUm","holeHighUm","shaftLowUm","shaftHighUm","holePpmK","shaftPpmK",
                  "holeDeltaC","shaftDeltaC","requiredRadialMm"})s[key]=0.;
    for(auto it=settings.begin();it!=settings.end();++it){
        require(s.contains(it.key()),"Unknown fit setting.");
        s[it.key()]=it.value();
    }
    const auto h=dimensions(pair,"hole",s),j=dimensions(pair,"shaft",s);
    const double offset=checked(pair["axisOffsetMm"],0.,1.e8);
    const double target=checked(s["requiredRadialMm"],0.,10000);
    // Uniform, unconstrained thermal expansion. Keep axis offset and axial
    // engagement fixed. Extremes are independent worst-case diameter limits.
    auto sample=[&](double t){
        const auto hole=h.factor(t),shaft=j.factor(t);
        const auto lo=(h.low*hole-j.high*shaft)/2-offset;
        const auto hi=(h.high*hole-j.low*shaft)/2-offset;
        return Json{{"fraction",t},{"holeDeltaC",s["holeDeltaC"].toDouble()*t},
                    {"shaftDeltaC",s["shaftDeltaC"].toDouble()*t},
                    {"minRadialMm",lo},{"maxRadialMm",hi},{"marginMm",lo-target},
                    {"meetsRequirement",lo-target>=-epsilon}};
    };
    QJsonArray rows;
    for(int i=0;i<=20;++i)rows.append(sample(i/20.));
    auto out=pair;
    out["settings"]=s;
    out["sweep"]=rows;
    const auto end=rows.last().toObject();
    for(auto key:{"minRadialMm","maxRadialMm","marginMm","meetsRequirement"})out[key]=end[key];
    out["fit"]=classification(end["minRadialMm"].toDouble(),end["maxRadialMm"].toDouble());
    out["holeMinMm"]=h.low*h.factor(1);
    out["holeMaxMm"]=h.high*h.factor(1);
    out["shaftMinMm"]=j.low*j.factor(1);
    out["shaftMaxMm"]=j.high*j.factor(1);
    out["minDiametralMm"]=h.low*h.factor(1)-j.high*j.factor(1);
    out["maxDiametralMm"]=h.high*h.factor(1)-j.low*j.factor(1);
    out["nominalRadialMm"]=(h.nominal-j.nominal)/2-offset;
    out["operatingRadialMm"]=(h.nominal*h.factor(1)-j.nominal*j.factor(1))/2-offset;

    // Along a proportional temperature ramp, the clearance margin is affine.
    // Use its endpoints for the limiting case and exact crossing, not just
    // the 21 chart samples. A bore change also expands with the housing.
    const double a=rows.first().toObject()["marginMm"].toDouble(),b=end["marginMm"].toDouble();
    const auto worst=std::min(a,b);
    out["worstMarginMm"]=worst;
    out["meetsSweepRequirement"]=worst>=-epsilon;
    out["requiredBoreIncreaseUm"]=worst>=-epsilon?0.:2000*std::max(-a,-b/h.factor(1));
    out["crossingFraction"]=QJsonValue::Null;
    if((a>=-epsilon)!=(b>=-epsilon))
        out["crossingFraction"]=std::clamp(a/(a-b),0.,1.);
    return out;
}

QJsonObject fitReport(const Assembly& a,const Build& b,const Json& request){
    const auto hole=request["holeId"].toInt(),shaft=request["shaftId"].toInt();
    const auto hf=request["holeFace"].toInt(),sf=request["shaftFace"].toInt();
    require(hole>0&&shaft>0&&hf>0&&sf>0,"Choose a bore and shaft from the current fit scan.");
    require(!request.contains("settings")||request["settings"].isObject(),"Expected a fit settings object.");
    const auto scan=scanFits(a,b,hole,shaft);
    for(const auto& item:scan["pairs"].toArray()){
        const auto pair=item.toObject();
        if(pair["holeFace"].toInt()==hf&&pair["shaftFace"].toInt()==sf)
            return evaluateFit(pair,request["settings"].toObject());
    }
    throw std::runtime_error("No eligible fit at those faces. Refresh the fit scan and check component roles.");
}

void exportFit(const Json& report,const QString& path){
    const auto ext=QFileInfo(path).suffix().toLower();
    require(ext=="csv"||ext=="json","Choose JSON for a scan or CSV/JSON for a fit.");
    const auto bytes=ext=="csv"?sweepCsv(report):QJsonDocument(report).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size()&&file.commit(),
            "Could not write fit report.");
}
}
