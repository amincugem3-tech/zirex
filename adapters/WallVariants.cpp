#include "WallVariants.h"
#include "Variants.h"
#include "Wall.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
void requireInput(const Assembly& source,const QString& parameter){
    const auto& params=source.parameters;
    auto it=std::find_if(params.begin(),params.end(),
                         [&](const Parameter& p){return p.name==parameter;});
    if(it==params.end()||!it->expression.isEmpty())
        throw std::runtime_error("Choose an existing, editable design parameter.");
}
Assembly withValue(const Assembly& source,const QString& parameter,double value){
    return applyVariant(source,QJsonArray{QJsonObject{{"name",parameter},{"value",value}}});
}
}

Assembly wallCandidate(const Assembly& source,const QString& parameter,double value){
    requireInput(source,parameter);
    if(!std::isfinite(value))throw std::runtime_error("Choose a finite input value.");
    auto original=rebuild(source);
    auto candidate=withValue(source,parameter,value);
    rebuild(candidate,&original);
    return candidate;
}

QJsonObject wallVariants(const Assembly& source,int id,double lower,double upper,
                         const QString& parameter,const std::vector<double>& values,bool surface){
    if(id<1||id>int(source.parts.size()))
        throw std::runtime_error("Choose an existing component ID.");
    if(!(lower>0&&lower<upper&&upper<=100000))
        throw std::runtime_error("Use limits with 0 < lower < upper <= 100000 mm.");
    if(values.empty()||values.size()>9||
       std::any_of(values.begin(),values.end(),[](double v){return !std::isfinite(v);}))
        throw std::runtime_error("Specify 1 to 9 finite parameter values.");
    requireInput(source,parameter);
    // Reject invalid base geometry before attempting any candidates. Only
    // immutable bodies at matching poses are reused between rebuilds.
    auto cache=rebuild(source);
    std::size_t remaining=2'000'000;
    QJsonArray rows;
    int failed=0;
    for(double value:values){
        QJsonObject row;
        try{
            const auto candidate=withValue(source,parameter,value);
            cache=rebuild(candidate,&cache);
            const auto& body=*cache.world.at(id-1);
            if(body.triangles.size()>remaining)
                throw std::runtime_error("Comparison exceeds two million samples. Run fewer values.");
            remaining-=body.triangles.size();
            const auto study=surface?analyzeSurfaceWall(body,lower,upper):analyzeWall(body,lower,upper);
            row=wallReport(study,id,candidate.parts.at(id-1).name,false);
            row["assemblyMassG"]=cache.mass;
            row["ok"]=true;
        }catch(const std::runtime_error& e){
            ++failed;
            row={{"ok",false},{"error",QString::fromUtf8(e.what()).left(2048)}};
        }
        row["value"]=value;
        rows.append(row);
    }
    return {{"mode",surface?"surface":"mesh"},{"parameter",parameter},{"id",id},{"lowerMm",lower},{"upperMm",upper},
            {"complete",failed==0},{"succeeded",int(values.size())-failed},
            {"failed",failed},{"rows",rows}};
}
}
