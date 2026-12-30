#include "Inspection.h"
#include <algorithm>
#include <stdexcept>

namespace zx {
QJsonObject facePage(const Assembly& a,const Build& b,int id,int first,int count){
    if(id<1||id>int(a.parts.size())||id>int(b.world.size())||!b.world.at(id-1))
        throw std::runtime_error("Choose an existing component ID.");
    const auto& g=*b.world.at(id-1);
    if(first<1||first>g.faces||count<1||count>64)
        throw std::runtime_error("Choose a valid starting face and a page size from 1 to 64.");
    QJsonArray rows;
    const auto n=std::min(count,g.faces-first+1);
    for(int i=0;i<n;++i)rows.append(describeFace(g,first+i));
    return {{"id",id},{"name",a.parts.at(id-1).name},{"faceCount",g.faces},{"faces",rows},
            {"first",first},{"next",first+n<=g.faces?QJsonValue(first+n):QJsonValue::Null}};
}

QJsonObject inspectPair(const Assembly& a,const Build& b,const QJsonObject& args){
    const bool check=args.contains("nominalMm")||args.contains("toleranceMm");
    if(check&&(!args["nominalMm"].isDouble()||!args["toleranceMm"].isDouble()))
        throw std::runtime_error("Supply nominalMm and toleranceMm together.");
    auto result=caliperReport(a,b,args["idA"].toInt(),args["faceA"].toInt(),
                                args["idB"].toInt(),args["faceB"].toInt());
    if(check)setCaliperTolerance(result,args["nominalMm"].toDouble(),args["toleranceMm"].toDouble());
    return result;
}
}
