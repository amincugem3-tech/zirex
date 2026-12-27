#include "Assembly.h"
#include "Calibration.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace zx {
double calibratedK(const Feature& feature,double blankLengthMm){
    const auto plan=sheetPlan(feature);
    if(!(blankLengthMm>0&&blankLengthMm<=100000))
        throw std::runtime_error("Enter a positive measured blank length up to 100000 mm.");
    // d(flatLength)/dK = thickness * sum of unsigned turn angles in radians.
    double slope=0;
    for(const auto& b:feature.bends)slope+=std::abs(b.angle);
    slope*=feature.height*std::numbers::pi/180.;
    const double zero=plan.flatLength-feature.kFactor*slope;
    const double limit=std::min(100000.,zero+.5*slope);
    if(blankLengthMm<zero-1.e-9||blankLengthMm>limit+1.e-9)
        throw std::runtime_error(QString("For K between 0 and 0.5 the blank must be %1 to %2 mm. Check tangent lengths, radii and angles.")
                                 .arg(zero,0,'f',6).arg(limit,0,'f',6).toStdString());
    return std::clamp((blankLengthMm-zero)/slope,0.,.5);
}

Assembly sheetDemo(){
    Assembly model;
    model.title="Top hat section";
    model.parts.push_back(preset(Kind::Sheet));
    model.parts[0].name="Formed rail";
    return model;
}

QJsonArray bendRows(const Feature& f){
    QJsonArray rows;
    for(const auto& b:f.bends)
        rows.append(QJsonObject{{"angle",b.angle},{"radius",b.radius},{"length",b.length}});
    return rows;
}

void readBends(Feature& f,const QJsonValue& rows){
    const auto array=rows.toArray();
    if(f.kind!=Kind::Sheet||array.isEmpty()||array.size()>12)
        throw std::runtime_error("Specify 1 to 12 bends on Sheet stock.");
    std::vector<Bend> bends;
    for(const auto& item:array){
        const auto row=item.toObject();
        if(row.size()!=3||!row["angle"].isDouble()||!row["radius"].isDouble()||!row["length"].isDouble())
            throw std::runtime_error("Each bend needs angle, inside radius and following straight length.");
        bends.push_back({row["angle"].toDouble(),row["radius"].toDouble(),row["length"].toDouble()});
    }
    f.bends=std::move(bends);
}

QJsonObject sheetReport(const Component& part){
    const auto& f=part.shape;
    const auto plan=sheetPlan(f);
    QJsonArray rows;
    double allowance=0;
    for(size_t i=0;i<f.bends.size();++i){
        const auto& b=f.bends[i];
        const auto& s=plan.stations.at(i);
        allowance+=s.allowance;
        rows.append(QJsonObject{{"bend",int(i+1)},{"angleDeg",b.angle},{"direction",b.angle>0?"up":"down"},
            {"insideRadiusMm",b.radius},{"straightAfterMm",b.length},{"allowanceMm",s.allowance},
            {"startMm",s.start},{"centerMm",s.center},{"endMm",s.end}});
    }
    return {{"name",part.name},{"firstStraightMm",f.length},{"widthMm",f.width},{"thicknessMm",f.height},
        {"kFactor",f.kFactor},{"flatLengthMm",plan.flatLength},{"midLengthMm",plan.midLength},
        {"totalAllowanceMm",allowance},{"blankAreaMm2",plan.flatLength*f.width},
        {"blankMassG",plan.flatLength*f.width*f.height*part.density/1000.},{"bends",rows},
        {"reference","Local flat X from first edge. Positive turns from +X towards +Z. Verify K and tooling on a coupon."}};
}
}
