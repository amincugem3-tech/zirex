#include "Agent.h"
#include "adapters/Draft.h"
#include "adapters/SectionStudy.h"
#include <QFileInfo>
#include <stdexcept>

namespace zx::ai {
namespace {
Json draft(Context& c,const Json& args){
    const int id=args["id"].toInt();
    const auto a=sectionSource(c.input(args["input"].toString()));
    if(id<1||id>int(a.parts.size()))throw std::runtime_error("Unknown component number.");
    const auto d=args["direction"].toArray();
    const Vec direction{d[0].toDouble(),d[1].toDouble(),d[2].toDouble()};
    const auto b=rebuild(a);
    const auto& g=*b.world.at(id-1);
    const auto& name=a.parts.at(id-1).name;
    const bool faces=args["faces"].toBool(false);
    // Keep detail below the worker's response limit. Export the complete
    // table as a file without repeating it in the MCP text and JSON payloads.
    if(faces&&g.faces>16384)
        throw std::runtime_error("Too many faces for inline detail. Omit faces or use zerix_draft_export.");
    const auto analysis=analyzeDraft(g,direction,args["minDeg"].toDouble());
    auto result=draftReport(analysis,id,name,faces);
    if(args.contains("output")){
        const auto path=c.output(args["output"].toString());
        exportDraft(analysis,id,name,path);
        result["mimeType"]=QFileInfo(path).suffix().toLower()=="csv"?"text/csv":"application/json";
    }
    return result;
}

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

    auto component=integer("One component ID. Use 1 for a single part or STEP file.");
    component["minimum"]=1;component["maximum"]=96;
    auto direction=array(num(),3,3);
    direction["description"]="Nonzero world pull vector [x,y,z]. Both directions are checked.";
    auto angle=num("Minimum draft in degrees. Facets at or below this absolute angle count as shallow.");
    angle["minimum"]=0;angle["maximum"]=45;
    Json pull{{"input",input},{"id",component},{"direction",direction},{"minDeg",angle}};
    auto detail=pull;
    detail["faces"]=boolean("Include per-face statistics, up to 16384 faces. Default false.");
    r.add("zerix_draft","Screen one component for two-sided mold release. Areas use mesh facets. "
          "Non-shallow facets are checked for self-occlusion from their centroids. "
          "Other components are ignored. Sampling can miss undercuts.",
          object(detail,{"input","id","direction","minDeg"}),Effect::Read,draft);
    pull["output"]=str("New .csv or .json file in this workspace.");
    r.add("zerix_draft_export","Save a two-sided mold draft report with per-face statistics for one component. "
          "Return the summary. Mesh and centroid sampling are approximate.",
          object(pull,{"input","id","direction","minDeg","output"}),Effect::Publish,draft);
}
}
