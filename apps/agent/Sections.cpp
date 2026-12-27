#include "Agent.h"
#include "adapters/SectionStudy.h"
#include <QFileInfo>

namespace zx::ai {
namespace {
Json run(Context& c,const Json& args,bool study){
    const auto a=sectionSource(c.input(args["input"].toString()));
    const auto b=rebuild(a);
    const auto axis=args["axis"].toString();
    const auto id=args["id"].toInt(0);
    const auto name=args["output"].toString();
    Json result;
    if(study){
        result=sectionStudy(a,b,axis,id,args["samples"].toInt(12));
        if(args.contains("output"))exportSectionStudy(result,c.output(name));
    }else{
        auto s=sectionAt(a,b,axis,args["offsetMm"].toDouble(),id);
        result=sectionResult(s,args["contours"].toBool());
        auto [low,high]=sectionRange(b,axis,id);
        result["rangeMm"]=QJsonArray{low,high};
        if(args.contains("output"))exportSection(s,c.output(name));
    }
    if(args.contains("output")){
        auto suffix=QFileInfo(name).suffix().toLower();
        result["mimeType"]=suffix=="csv"?"text/csv":suffix=="dxf"?"image/vnd.dxf":
                           suffix=="svg"?"image/svg+xml":"application/json";
    }
    return result;
}
}

void addSections(Registry& r){
    const auto input=str("Saved .zasm assembly or one .zirex, .step or .stp component.");
    auto id=integer("Optional component ID. Omit or use 0 for all components. Overlapping parts add separately.");
    id["minimum"]=0;id["maximum"]=96;
    auto axis=str("World normal. X uses Y/Z in plane, Y uses Z/X, Z uses X/Y.",{"X","Y","Z"});
    auto offset=num("Absolute coordinate along the normal in world mm, not a fraction.");
    auto samples=integer("Number of equal-width midpoint samples, default 12.");
    samples["minimum"]=2;samples["maximum"]=61;
    Json common{{"input",input},{"axis",axis},{"id",id}};
    auto single=common;single["offsetMm"]=offset;
    auto profile=common;profile["samples"]=samples;
    auto one=[](Context& c,const Json& args){return run(c,args,false);};
    auto many=[](Context& c,const Json& args){return run(c,args,true);};
    auto read=single;
    read["contours"]=boolean("Include ordered UV boundary loops in mm, circular sweeps in signed degrees, and polylines for general curves.");
    r.add("zerix_section","Intersect B-rep solids with a world plane. Return area, total perimeter including holes, "
          "centroid, centroidal and principal second moments of area (mm^4), and per-part results. "
          "An empty section has no centroid. Coincident faces may contribute.",
          object(read,{"input","axis","offsetMm"}),Effect::Read,one);
    single["output"]=str("New .dxf, .svg, .csv or .json file in this workspace.");
    r.add("zerix_section_export","Save the actual section of placed solids. DXF in UV mm, SVG sheet, CSV metrics "
          "or JSON with ordered contours. Use zerix_layout for nominal machining profiles instead.",
          object(single,{"input","axis","offsetMm","output"}),Effect::Publish,one);
    r.add("zerix_section_study","Sample parallel B-rep sections across the selected bounds. Returns per-sample metrics, "
          "minimum occupied and maximum area sample numbers (one-based), and midpoint volume estimate compared "
          "with solid volume. Sampling can miss features. This does not evaluate strength.",
          object(profile,{"input","axis"}),Effect::Read,many);
    profile["output"]=str("New .csv or .json report.");
    r.add("zerix_section_study_export","Save a midpoint section study across the selected bounds as CSV rows or full JSON. "
          "The estimated volume and extrema depend on sample count.",
          object(profile,{"input","axis","output"}),Effect::Publish,many);
}
}
