#include "Fits.h"
#include "adapters/Fit.h"
#include <QFileInfo>
#include <stdexcept>

namespace zx::ai {
namespace {
Json bounded(Json field,double lo,double hi){
    field["minimum"]=lo;field["maximum"]=hi;
    return field;
}
Json conditions(){
    Json properties;
    for(QString side:{"hole","shaft"}){
        properties[side+"LowUm"]=bounded(num("Signed lower diameter deviation in micrometres."),-100000,100000);
        properties[side+"HighUm"]=bounded(num("Signed upper diameter deviation in micrometres, >= low."),-100000,100000);
        properties[side+"PpmK"]=bounded(num("Linear expansion coefficient in ppm/K."),-100,500);
        properties[side+"DeltaC"]=bounded(num("Temperature change from the reference state in degrees Celsius."),-1000,1000);
    }
    properties["requiredRadialMm"]=bounded(num("Minimum required one-sided radial clearance in mm."),0,10000);
    auto s=object(properties);
    s["description"]="Optional limits and operating conditions. All omitted values are zero. No material assumptions.";
    return s;
}
Json inspect(Context& c,const Json& args,bool scan){
    const auto path=c.input(args["input"].toString());
    if(!path.endsWith(".zasm",Qt::CaseInsensitive))
        throw std::runtime_error("Choose a .zasm assembly with distinct components.");
    const auto a=loadAssembly(path);
    const auto b=rebuild(a);
    auto result=scan?scanFits(a,b,args["holeId"].toInt(),args["shaftId"].toInt()):fitReport(a,b,args);
    if(args.contains("output")){
        const auto output=c.output(args["output"].toString());
        result["inputSha256"]=sha256(path);
        exportFit(result,output);
        result["mimeType"]=QFileInfo(output).suffix().toLower()=="csv"?"text/csv":"application/json";
    }
    return result;
}
}

Json fitFields(bool scan){
    auto id=bounded(integer(scan?"Optional component filter, zero for all.":"Component ID from a fresh scan."),scan?0:1,96);
    Json fields{{"holeId",id},{"shaftId",id}};
    if(!scan){
        auto face=bounded(integer("One-based CAD face number in this component from the same fit scan."),1,1000000);
        fields["holeFace"]=face;fields["shaftFace"]=face;
        fields["settings"]=conditions();
    }
    return fields;
}
void addFits(Registry& r){
    for(bool scan:{true,false}){
        auto fields=fitFields(scan);
        fields["input"]=str("Existing workspace .zasm file.");
        QStringList required{"input"};
        if(!scan)required.append({"holeId","holeFace","shaftId","shaftFace"});
        auto call=[scan](Context& c,const Json& args){return inspect(c,args,scan);};
        const QString name=scan?"zerix_fits":"zerix_fit";
        const QString purpose=scan?
            "Find candidate bore and shaft pairs on different placed components. Scans regular full cylindrical "
            "bands with parallel axes, similar diameter, nearby centers and positive axial overlap. "
            "Check skippedCylinders and verify intent. No assembly-wide interference guarantee.":
            "Evaluate one pair from zerix_fits. Use expectedSha256 from that scan. Signed radial gap includes "
            "axis offset. Check both the final margin and worstMarginMm along the linear temperature ramp. "
            "Free uniform expansion with fixed axes, no deformation or fit standard assumed.";
        r.add(name,purpose,object(fields,required),Effect::Read,call);
        fields["output"]=str(scan?"New workspace .json scan file.":"New workspace .json report or .csv table with 21 temperature steps.");
        required.append("output");
        r.add(name+"_export","Save a report to a new file. "+purpose,object(fields,required),Effect::Publish,call);
    }
}
}
