#include "Fits.h"
#include "adapters/Fit.h"
#include "adapters/FitWindow.h"
#include "adapters/FitStudy.h"
#include <QFileInfo>
#include <stdexcept>

namespace zx::ai {
namespace {
Json bounded(Json field,double lo,double hi){
    field["minimum"]=lo;field["maximum"]=hi;
    return field;
}
Json conditions(FitMode mode){
    Json properties;
    for(QString side:{"hole","shaft"}){
        properties[side+"LowUm"]=bounded(num("Signed lower diameter deviation in micrometres."),-100000,100000);
        properties[side+"HighUm"]=bounded(num("Signed upper diameter deviation in micrometres, >= low."),-100000,100000);
        properties[side+"PpmK"]=bounded(num("Linear expansion coefficient in ppm/K."),-100,500);
        properties[side+"DeltaC"]=bounded(num("Temperature change from the reference state in degrees Celsius."),-1000,1000);
        if(mode==FitMode::Window)
            properties[side+"StartC"]=bounded(num("Start of the range in degrees Celsius relative to the reference. Default 0. May exceed the end change."),-1000,1000);
    }
    properties["requiredRadialMm"]=bounded(num("Minimum required one-sided radial clearance in mm."),0,10000);
    if(mode==FitMode::Window){
        properties["maximumRadialMm"]=bounded(num("Maximum permitted one-sided radial clearance in mm, >= requiredRadialMm."),0,10000);
        properties["boreStepUm"]=bounded(num("Increment for signed changes to the nominal bore diameter in micrometres. Default 1."),.001,10000);
        auto s=object(properties,{"maximumRadialMm"});
        s["description"]="Independent temperature ranges from each StartC to DeltaC. Both are changes from reference. "
                         "Omitted deviations, coefficients, temperatures and minimum clearance are zero.";
        return s;
    }
    auto s=object(properties);
    s["description"]="Optional limits and operating conditions. All omitted values are zero. No material assumptions.";
    return s;
}
Json study(Context& c,Json args){
    const auto path=c.input(args.take("input").toString());
    if(!path.endsWith(".zasm",Qt::CaseInsensitive))
        throw std::runtime_error("Choose a .zasm assembly with linked dimensions.");
    const auto output=args.contains("output")?c.output(args.take("output").toString()):QString{};
    const auto source=loadAssembly(path);
    if(args.contains("index")){
        const auto index=args.take("index").toInt();
        if(!output.endsWith(".zasm",Qt::CaseInsensitive))
            throw std::runtime_error("Choose a new .zasm file for this design.");
        const auto verified=fitStudyCandidate(source,args,index);
        saveAssembly(verified,output);
        return {{"index",index},{"parameter",args.value("parameter")},
                {"value",args.value("values").toArray().at(index-1)}};
    }
    auto report=fitStudy(source,args);
    if(!output.isEmpty()){
        report["inputSha256"]=sha256(path);
        exportFitStudy(report,output);
        report["mimeType"]=QFileInfo(output).suffix().toLower()=="csv"?"text/csv":"application/json";
    }
    return report;
}

Json inspect(Context& c,const Json& args,FitMode mode){
    const auto path=c.input(args["input"].toString());
    if(!path.endsWith(".zasm",Qt::CaseInsensitive))
        throw std::runtime_error("Choose a .zasm assembly with distinct components.");
    const auto a=loadAssembly(path);
    const auto b=rebuild(a);
    Json result;
    switch(mode){
        case FitMode::Scan: result=scanFits(a,b,args["holeId"].toInt(),args["shaftId"].toInt());break;
        case FitMode::Ramp: result=fitReport(a,b,args);break;
        case FitMode::Window: result=fitWindowReport(a,b,args);break;
    }
    if(args.contains("output")){
        const auto output=c.output(args["output"].toString());
        result["inputSha256"]=sha256(path);
        if(mode==FitMode::Window)exportFitWindow(result,output);
        else exportFit(result,output);
        result["mimeType"]=QFileInfo(output).suffix().toLower()=="csv"?"text/csv":"application/json";
    }
    return result;
}
}

Json fitFields(FitMode mode){
    const bool scan=mode==FitMode::Scan;
    auto id=bounded(integer(scan?"Optional component filter, zero for all.":"Component ID from a fresh scan."),scan?0:1,96);
    Json fields{{"holeId",id},{"shaftId",id}};
    if(!scan){
        auto face=bounded(integer("One-based CAD face number in this component from the same fit scan."),1,1000000);
        fields["holeFace"]=face;fields["shaftFace"]=face;
        fields["settings"]=conditions(mode);
    }
    return fields;
}
Json fitStudyFields(){
    const auto id=bounded(integer("Component ID from a scan with exactly one fit for these two components."),1,96);
    auto values=array(num("Absolute design parameter value in mm."),1,16);
    values["uniqueItems"]=true;
    return {{"holeId",id},{"shaftId",id},{"parameter",str("Editable length input from zerix_parameters.")},
            {"values",values},{"settings",conditions(FitMode::Window)}};
}

void addFits(Registry& r){
    auto add=[&](FitMode mode,const QString& name,const QString& purpose,const QString& output){
        auto fields=fitFields(mode);
        fields["input"]=str("Existing workspace .zasm file.");
        QStringList required{"input"};
        if(mode!=FitMode::Scan)required.append({"holeId","holeFace","shaftId","shaftFace"});
        if(mode==FitMode::Window)required.append("settings");
        auto call=[mode](Context& c,const Json& args){return inspect(c,args,mode);};
        r.add(name,purpose,object(fields,required),Effect::Read,call);
        fields["output"]=str(output);
        required.append("output");
        r.add(name+"_export","Save a report to a new file. "+purpose,object(fields,required),Effect::Publish,call);
    };
    add(FitMode::Scan,"zerix_fits",
        "Find candidate bore and shaft pairs on different placed components. Scans regular full cylindrical "
        "bands with parallel axes, similar diameter, nearby centers and positive axial overlap. "
        "Check skippedCylinders and verify intent. No assembly-wide interference guarantee.",
        "New workspace .json scan file.");
    add(FitMode::Ramp,"zerix_fit",
        "Evaluate one pair from zerix_fits. Use expectedSha256 from that scan. Signed radial gap includes "
        "axis offset. Check both the final margin and worstMarginMm along the linear temperature ramp. "
        "Free uniform expansion with fixed axes, no deformation or fit standard assumed.",
        "New workspace .json report or .csv table with 21 temperature steps.");
    add(FitMode::Window,"zerix_fit_window",
        "Check both bounds on the nearest-side radial gap for independent bore and shaft temperatures. "
        "Use IDs and expectedSha256 from zerix_fits. Returns four corners and a nominal diameter change "
        "when feasible on the requested step grid. Free uniform expansion with fixed axes. Does not edit CAD.",
        "New workspace .json report or .csv table with four temperature corners.");

    auto fields=fitStudyFields();
    fields["input"]=str("Existing workspace .zasm file.");
    QStringList required{"input","holeId","shaftId","parameter","values","settings"};
    const QString purpose="Rebuild 1 to 16 independent designs from the same assembly. Use an unambiguous "
        "component pair from zerix_fits. Check both thermal bounds and nominal assembly interference. "
        "Among eligible rows nearestIndex minimizes the parameter change and balancedIndex maximizes the "
        "smaller margin. Both are one-based or null. Check failed rows before selecting a design.";
    r.add("zerix_fit_study",purpose,object(fields,required),Effect::Read,study);
    fields["output"]=str("New workspace .json report or .csv table of candidates.");
    required.append("output");
    r.add("zerix_fit_study_export","Save the results to a new file. "+purpose,
          object(fields,required),Effect::Publish,study);
    fields["output"]=str("New workspace .zasm file for a verified candidate.");
    fields["index"]=bounded(integer("One-based input position in values."),1,16);
    required.append({"index","expectedSha256"});
    r.add("zerix_fit_study_save","Rebuild and recheck one eligible row into a new assembly copy. Pass "
          "expectedSha256 from the study inputSha256, repeat the same settings and ordered values, and "
          "choose a one-based index. Never changes the source or the live editor.",
          object(fields,required),Effect::Publish,study);
}
}
