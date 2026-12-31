#include "FitWindow.h"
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
constexpr double epsilon=1.e-10; // radial mm, as in evaluateFit
void require(bool ok,const char* message){
    if(!ok)throw std::runtime_error(message);
}
double take(Json& settings,const QString& key,double low,double high,double fallback){
    if(!settings.contains(key))return fallback;
    const auto value=settings.take(key);
    const auto x=value.toDouble();
    require(value.isDouble()&&std::isfinite(x)&&x>=low&&x<=high,
            "Check the maximum clearance, starting temperatures and diameter step.");
    return x;
}

// Bounds on nominal bore *diameter* change in micrometres. For a fixed
// temperature pair, an adjustment u adds slope*u to both radial clearances.
struct Changes {
    double low,high,allowedLow,allowedHigh;
    explicit Changes(double d)
        :low(std::nextafter(-1000*d,0.)),high(1000*(1.e8-d)),
         allowedLow(low),allowedHigh(high){}
    void intersect(double lowerMargin,double upperMargin,double slope){
        low=std::max(low,-lowerMargin/slope);
        high=std::min(high,upperMargin/slope);
        // Keep the numeric allowance in radial mm. Converting a rounded
        // micrometre interval directly to integer steps loses exact contacts.
        allowedLow=std::max(allowedLow,(-lowerMargin-epsilon)/slope);
        allowedHigh=std::min(allowedHigh,(upperMargin+epsilon)/slope);
    }
    void summarize(Json& report,double step) const{
        const bool feasible=allowedLow<=allowedHigh;
        const double first=std::ceil(allowedLow/step),last=std::floor(allowedHigh/step);
        const bool fits=first<=last;
        report["minBoreChangeUm"]=low;
        report["maxBoreChangeUm"]=high;
        report["feasible"]=feasible;
        report["stepFeasible"]=fits;
        for(auto key:{"minStepChangeUm","maxStepChangeUm","recommendedChangeUm",
                      "recommendedDiameterMm","recommendedMinRadialMm","recommendedMaxRadialMm"})
            report[key]=QJsonValue::Null;
        if(!fits)return;
        report["minStepChangeUm"]=first*step;
        report["maxStepChangeUm"]=last*step;
        const double delta=std::clamp(0.,first,last)*step;
        report["recommendedChangeUm"]=delta;
        report["recommendedDiameterMm"]=report["holeDiameterMm"].toDouble()+delta/1000;
        const double ppm=report["settings"].toObject()["holePpmK"].toDouble();
        double minGap=std::numeric_limits<double>::infinity(),maxGap=-minGap;
        for(const auto& item:report["corners"].toArray()){
            const auto corner=item.toObject();
            const auto shift=delta*(1+ppm*1.e-6*corner["holeDeltaC"].toDouble())/2000;
            minGap=std::min(minGap,corner["minRadialMm"].toDouble()+shift);
            maxGap=std::max(maxGap,corner["maxRadialMm"].toDouble()+shift);
        }
        report["recommendedMinRadialMm"]=minGap;
        report["recommendedMaxRadialMm"]=maxGap;
    }
};

QByteArray windowCsv(const Json& report){
    const auto settings=report["settings"].toObject();
    const auto corners=report["corners"].toArray();
    require(corners.size()==4,"Expected a four-corner fit window.");
    QByteArray header,bytes;
    for(const auto& item:corners){
        const auto row=item.toObject();
        QByteArray line;
        auto put=[&](const Json& src,const char* key,const char* name=nullptr){
            if(bytes.isEmpty()){header+=name?name:key;header+=',';}
            const auto v=src[key];
            if(v.isBool())line+=v.toBool()?"true":"false";
            else if(v.isDouble())line+=QByteArray::number(v.toDouble(),'g',17);
            else require(v.isNull(),"Incomplete fit window report.");
            line+=',';
        };
        for(auto key:{"holeId","holeFace","shaftId","shaftFace","holeDiameterMm","shaftDiameterMm",
                      "axisOffsetMm","overlapMm"})put(report,key);
        for(auto key:{"holeLowUm","holeHighUm","shaftLowUm","shaftHighUm","holePpmK","shaftPpmK",
                      "requiredRadialMm","maximumRadialMm","boreStepUm","holeStartC","shaftStartC"})put(settings,key);
        put(settings,"holeDeltaC","holeEndC");
        put(settings,"shaftDeltaC","shaftEndC");
        for(auto key:{"holeDeltaC","shaftDeltaC","minRadialMm","maxRadialMm",
                      "lowerMarginMm","upperMarginMm","meetsWindow"})put(row,key);
        put(report,"meetsWindow","allCornersMeetWindow");
        for(auto key:{"minBoreChangeUm","maxBoreChangeUm","feasible","stepFeasible",
                      "minStepChangeUm","maxStepChangeUm","recommendedChangeUm","recommendedDiameterMm",
                      "recommendedMinRadialMm","recommendedMaxRadialMm"})put(report,key);
        line.chop(1);
        bytes+=line+"\r\n";
    }
    header.chop(1);
    return header+"\r\n"+bytes;
}
}

QJsonObject evaluateFitWindow(const Json& pair,const Json& settings){
    auto base=settings;
    require(base.contains("maximumRadialMm"),"A maximum radial clearance is required.");
    const auto upper=take(base,"maximumRadialMm",0.,10000.,0.);
    const auto startH=take(base,"holeStartC",-1000.,1000.,0.);
    const auto startS=take(base,"shaftStartC",-1000.,1000.,0.);
    const auto step=take(base,"boreStepUm",.001,10000.,1.);
    const auto end=evaluateFit(pair,base);
    auto normalized=end["settings"].toObject();
    const auto lower=normalized["requiredRadialMm"].toDouble();
    require(lower<=upper,"The maximum clearance must be at least the required minimum.");
    normalized["maximumRadialMm"]=upper;
    normalized["holeStartC"]=startH;
    normalized["shaftStartC"]=startS;
    normalized["boreStepUm"]=step;
    auto out=pair;
    out["settings"]=normalized;
    Changes changes(pair["holeDiameterMm"].toDouble());
    double minGap=std::numeric_limits<double>::infinity(),maxGap=-minGap;
    QJsonArray rows;
    // At every fixed diameter, both margins are affine in the two independent
    // temperatures. Their extrema over the rectangle occur at its corners,
    // including reversed or degenerate ranges. Retain all four for traceability.
    for(int i=0;i<4;++i){
        const auto h=i&2?normalized["holeDeltaC"].toDouble():startH;
        const auto s=i&1?normalized["shaftDeltaC"].toDouble():startS;
        base["holeDeltaC"]=h;
        base["shaftDeltaC"]=s;
        const auto r=i==3?end:evaluateFit(pair,base);
        const auto lo=r["minRadialMm"].toDouble(),hi=r["maxRadialMm"].toDouble();
        const auto lowerMargin=lo-lower,upperMargin=upper-hi;
        if(lo<minGap){minGap=lo;out["lowerCorner"]=i;}
        if(hi>maxGap){maxGap=hi;out["upperCorner"]=i;}
        rows.append(Json{{"holeDeltaC",h},{"shaftDeltaC",s},{"minRadialMm",lo},{"maxRadialMm",hi},
                         {"lowerMarginMm",lowerMargin},{"upperMarginMm",upperMargin},
                         {"meetsWindow",lowerMargin>=-epsilon&&upperMargin>=-epsilon}});
        const double slope=(1+normalized["holePpmK"].toDouble()*1.e-6*h)/2000;
        changes.intersect(lowerMargin,upperMargin,slope);
    }
    out["corners"]=rows;
    out["minRadialMm"]=minGap;
    out["maxRadialMm"]=maxGap;
    out["lowerMarginMm"]=minGap-lower;
    out["upperMarginMm"]=upper-maxGap;
    out["meetsWindow"]=minGap-lower>=-epsilon&&upper-maxGap>=-epsilon;
    changes.summarize(out,step);
    return out;
}

QJsonObject fitWindowReport(const Assembly& a,const Build& b,const Json& request){
    const auto h=request["holeId"].toInt(),s=request["shaftId"].toInt();
    const auto hf=request["holeFace"].toInt(),sf=request["shaftFace"].toInt();
    require(h>0&&s>0&&hf>0&&sf>0,"Choose a bore and shaft from the current fit scan.");
    require(request["settings"].isObject(),"Expected a fit window settings object.");
    const auto scan=scanFits(a,b,h,s);
    for(const auto& item:scan["pairs"].toArray()){
        const auto pair=item.toObject();
        if(pair["holeFace"].toInt()==hf&&pair["shaftFace"].toInt()==sf)
            return evaluateFitWindow(pair,request["settings"].toObject());
    }
    throw std::runtime_error("No eligible fit at those faces. Refresh the fit scan and check component roles.");
}

void exportFitWindow(const Json& report,const QString& path){
    const auto ext=QFileInfo(path).suffix().toLower();
    require(ext=="csv"||ext=="json","Choose JSON or CSV for a fit window.");
    const auto bytes=ext=="csv"?windowCsv(report):QJsonDocument(report).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size()&&file.commit(),
            "Could not write fit window report.");
}
}
