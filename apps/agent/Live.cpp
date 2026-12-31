#include "Fits.h"
#include "Agent.h"
#include "adapters/Assembly.h"
#include "adapters/LiveChannel.h"
#include <QFile>
#include <stdexcept>

namespace zx::ai {
namespace {
constexpr int maxAssembly=24*1024*1024;

Json assemblyName(QString description){
    Json s=str(description);
    s["maxLength"]=160;
    s["pattern"]="^.+[.][zZ][aA][sS][mM]$";
    return s;
}
Json bounded(QString description,int low,int high){
    Json s=integer(description);
    s["minimum"]=low;
    s["maximum"]=high;
    return s;
}

QString proposalBytes(Context& c,const QString& input){
    const auto path=c.input(input);
    QFile file(path);
    if(!file.open(QFile::ReadOnly)||file.size()<=0||file.size()>maxAssembly)
        throw std::runtime_error("Live proposals require a .zasm file of at most 24 MiB.");
    // Reject invalid geometry in the isolated worker before sending the
    // proposal to the interactive process. Keep the original file bytes.
    rebuild(loadAssembly(path));
    const auto data=file.read(maxAssembly+1);
    if(data.isEmpty()||data.size()!=file.size()||data.size()>maxAssembly)
        throw std::runtime_error("Cannot read the complete proposal.");
    return QString::fromLatin1(data.toBase64());
}

void stageSnapshot(const QString& target,const QString& encoded){
    if(encoded.isEmpty()||encoded.size()>maxAssembly/3*4)
        throw std::runtime_error("Expected a live assembly snapshot up to 24 MiB.");
    const auto data=QByteArray::fromBase64(encoded.toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
    QFile file(target);
    if(data.isEmpty()||data.size()>maxAssembly||!file.open(QFile::WriteOnly|QFile::NewOnly)||
       file.write(data)!=data.size()||!file.flush())
        throw std::runtime_error("Could not stage the live assembly snapshot.");
    file.close();
    loadAssembly(target);
}

Handler bridge(const QString& tool,Effect effect){
    return [tool,effect](Context& c,Json args){
        if(c.live.isEmpty()||(c.readOnly&&effect!=Effect::Read))
            throw std::runtime_error("Live operation unavailable in this session.");
        const bool bookmark=tool=="zerix_live_view"&&args.contains("bookmark");
        if(bookmark){
            const auto operation=args["bookmark"].toObject();
            if(args.size()!=2)
                throw std::runtime_error("Use only revision and bookmark. Change the view in a separate call.");
            if(operation.contains("label")&&operation["action"]!="save")
                throw std::runtime_error("Only saving a camera bookmark accepts a label.");
        }
        // File paths belong to the agent. The desktop receives only the
        // workspace binding and, for proposals, a copy of the input bytes.
        const auto input=args.take("input").toString();
        const auto output=args.take("output").toString();
        args.remove("expectedSha256");
        Json request{{"tool",tool},{"workspace",c.workspace},{"args",args}};
        QString target;
        if(tool=="zerix_live_propose")request["assembly"]=proposalBytes(c,input);
        if(tool=="zerix_live_snapshot")target=c.output(output);
        Json reply;
        try{
            reply=zx::liveCall(c.live,request);
        }catch(const std::exception& error){
            if(effect==Effect::View||effect==Effect::Edit)
                throw std::runtime_error("No desktop acknowledgement. The change may have completed. "
                                         "Check the live session and zerix_live_state before retrying.");
            throw std::runtime_error(std::string("Live request failed. ")+error.what());
        }
        if(!reply["ok"].toBool())
            throw std::runtime_error(reply["error"].toString("The desktop rejected this operation.").left(2048).toStdString());
        // Earlier desktop builds ignore unknown optional view properties.
        // Do not report a successful save, recall or removal on those builds.
        if(bookmark&&(!reply["bookmarks"].isArray()||!reply["cameraPose"].isObject()))
            throw std::runtime_error("Camera bookmark not confirmed. Use a matching Zerix desktop and agent.");
        if(tool=="zerix_live_image"&&args.value("bookmarks").toBool()&&!reply["cameraSheet"].toBool())
            throw std::runtime_error("The desktop did not return a camera sheet. Use a matching Zerix desktop and agent.");
        if(tool=="zerix_live_wall"&&args["mode"]=="surface"&&reply["mode"]!="surface")
            throw std::runtime_error("CAD surface mode was not confirmed. Update the Zerix desktop.");
        auto assembly=reply.take("assembly");
        if(!target.isEmpty())stageSnapshot(target,assembly.toString());
        return reply;
    };
}
}

void addLive(Registry& r){
    auto add=[&](QString name,QString description,Json schema,Effect effect){
        r.add(name,description,schema,effect,bridge(name,effect));
    };
    Json revision=str("Exact revision returned by zerix_live_state. Refresh and re-evaluate after a conflict.");
    revision["minLength"]=1;
    revision["maxLength"]=256;
    revision["pattern"]="\\S";
    add("zerix_live_state","Read the shared assembly, dimensions, selection, revision and permissions. cameraPose reports angles in degrees, zoom, pan in logical pixels and projection. bookmarks lists occupied camera slots and labels. Wait for ready before capturing or changing the view.",
        object(),Effect::Read);
    add("zerix_live_image","Capture the shared CAD viewport as a PNG or get a labelled sheet of saved camera views. Returns an MCP image or base64 in local JSON.",
        object({{"bookmarks",boolean("True renders all occupied camera slots with current visibility and selection, without moving the camera. Requires at least one saved view. Default false.")}}),
        Effect::Read);
    Json minimum=num("Shallow threshold in degrees, inclusive.");
    minimum["minimum"]=0;
    minimum["maximum"]=45;
    add("zerix_live_draft","Inspect a placed component in the open assembly for two-sided mold draft. Returns mesh area estimates, including shallow facets and sampled self-occlusion, without moving the editor camera. Optionally receive a PNG inspection sheet.",
        object({{"revision",revision},{"id",bounded("One-based component ID.",1,96)},
                {"direction",array(num("Nonzero world pull vector, ordered X, Y, Z."),3,3)},
                {"face",bounded("Optional face number from this revision. Return surface statistics and a sampleBlocker face for a blocked ray.",1,1000000)},
                {"minDeg",minimum},{"image",boolean("Include a labelled PNG inspection sheet. Default false.")}},
               {"revision","id","direction","minDeg"}),Effect::Read);
    const auto face=bounded("One-based CAD face ID in this revision.",1,1000000);
    const auto component=bounded("One-based component ID.",1,96);
    add("zerix_live_faces","List trimmed CAD faces for one component. Returns world coordinates, area, "
        "type and applicable diameters and directions. Pass next as first for another page.",
        object({{"revision",revision},{"id",component},{"first",face},{"count",bounded("Page size, default 32.",1,64)}},
               {"revision","id"}),Effect::Read);
    auto scan=fitFields(FitMode::Scan);scan["revision"]=revision;
    add("zerix_live_fits","Find candidate bore and shaft face pairs in the open assembly. Only full parallel "
        "cylindrical bands on different components are eligible. Review skipped faces separately.",
        object(scan,{"revision"}),Effect::Read);
    auto fit=fitFields(FitMode::Ramp);fit["revision"]=revision;fit["image"]=boolean("Include a PNG fit sheet.");
    add("zerix_live_fit","Evaluate one pair from zerix_live_fits at the same revision. Reports clearance "
        "limits and a thermal sweep using independent diameter errors and fixed axes.",
        object(fit,{"revision","holeId","holeFace","shaftId","shaftFace"}),Effect::Read);
    auto window=fitFields(FitMode::Window);
    window["revision"]=revision;window["image"]=boolean("Include a PNG temperature map.");
    add("zerix_live_fit_window","Check nearest-side radial clearance limits over independent bore and shaft "
        "temperature ranges for a pair from zerix_live_fits at this revision. Suggests a stepped diameter "
        "change when possible. Free uniform expansion with fixed axes. Does not edit CAD.",
        object(window,{"revision","holeId","holeFace","shaftId","shaftFace","settings"}),Effect::Read);
    auto study=fitStudyFields();
    study["revision"]=revision;study["image"]=boolean("Include a PNG comparison of the candidates.");
    add("zerix_live_fit_study","Compare independent design values on the current assembly revision. "
        "Requires a unique shaft and bore pair. Rank rows that satisfy thermal limits and nominal "
        "interference checks by smallest parameter change or largest minimum margin. Never applies a change.",
        object(study,{"revision","holeId","shaftId","parameter","values","settings"}),Effect::Read);
    auto deltaLimit=num("Flag matched plane shifts, diameter changes or axis offsets above this many mm.");
    deltaLimit["minimum"]=0;deltaLimit["maximum"]=100000000;
    add("zerix_live_delta","Compare two components in the open assembly at this revision. One solid per component, "
        "up to 256 faces each. Uses world coordinates by default. Local removes assembly placement. "
        "Returns added/removed/common material in mm3 and estimated plane and cylinder matches.",
        object({{"revision",revision},{"beforeId",component},{"afterId",component},{"toleranceMm",deltaLimit},
                {"frame",str("Reference frame, default world.",{"world","local"})},
                {"image",boolean("Include a PNG comparison sheet.")}},
               {"revision","beforeId","afterId","toleranceMm"}),Effect::Read);
    auto nominal=num("Nominal mm, only with toleranceMm.");
    auto tolerance=num("Symmetric +/- allowance in mm, only with nominalMm.");
    for(auto bound:{&nominal,&tolerance}){(*bound)["minimum"]=0;(*bound)["maximum"]=100000000;}
    add("zerix_live_caliper","Measure the unsigned shortest gap between two trimmed CAD faces of the open model. "
        "Use zerix_live_faces to discover IDs. Optionally compare to a tolerance and include a PNG sheet.",
        object({{"revision",revision},{"idA",component},{"idB",component},{"faceA",face},{"faceB",face},
                {"nominalMm",nominal},{"toleranceMm",tolerance},{"image",boolean("Return a PNG inspection sheet.")}},
               {"revision","idA","faceA","idB","faceB"}),Effect::Read);
    Json limit=num("Thickness in mm. Require 0 < lowerMm < upperMm <= 100000.");
    limit["minimum"]=0;
    limit["maximum"]=100000;
    add("zerix_live_wall","Check a placed component in the open assembly. Sample interior chords to the first exit within 45 degrees of an opposing normal. Reports estimated surface areas and unresolved samples. Optional PNG and face detail. Does not move the camera.",
        object({{"revision",revision},{"id",bounded("One-based component ID.",1,96)},
                {"face",bounded("Optional face number from this revision.",1,1000000)},
                {"lowerMm",limit},{"upperMm",limit},
                {"mode",str("Default mesh. Surface uses the trimmed CAD geometry at sample points.",{"mesh","surface"})},
                {"image",boolean("Include a PNG wall thickness sheet. Default false.")}},
               {"revision","id","lowerMm","upperMm"}),Effect::Read);
    add("zerix_live_snapshot","Save the shared assembly at a specific revision to a new .zasm file, up to 24 MiB. Edit that file to prepare a proposal.",
        object({{"revision",revision},{"output",assemblyName("New workspace .zasm filename.")}},
               {"revision","output"}),Effect::Publish);
    Json label=str("Optional unique name when saving. Defaults to View N. No control characters.");
    label["minLength"]=1;
    label["maxLength"]=40;
    label["pattern"]="\\S";
    Json bookmark=object({
        {"action",str("Save to an empty slot, recall immediately, or delete an occupied slot.",{"save","recall","delete"})},
        {"slot",bounded("One-based camera slot for this open assembly.",1,9)},
        {"label",label}},{"action","slot"});
    bookmark["description"]="Send only revision and bookmark. Stores camera pose in memory. Visibility and selection stay unchanged.";
    add("zerix_live_view","Change the shared view or selection, or manage a camera bookmark without editing assembly geometry. Check slots with zerix_live_state. Use zerix_live_image to see the result.",
        object({{"revision",revision},{"id",bounded("Select this one-based component ID.",1,96)},
                {"camera",str("Standard view.",{"Iso","Front","Right","Top","Back","Bottom","Left"})},
                {"isolate",boolean("Show only the selected component.")},{"fit",boolean("Fit visible geometry.")},
                {"dimensions",boolean("Display dimensions.")},{"wire",boolean("Display wireframe.")},
                {"explode",bounded("Explode spacing in mm. Zero restores the assembly.",0,60)},
                {"bookmark",bookmark}},
               {"revision"}),Effect::View);
    add("zerix_live_propose","Send a workspace assembly for desktop review. Default is review only. Use apply:true only with direct-edit permission and a user request. Check state after interruptions.",
        object({{"revision",revision},{"input",assemblyName("Workspace .zasm filename, up to 24 MiB.")},
                {"apply",boolean("Apply directly to the shared assembly instead of requesting review. Default false.")}},
               {"revision","input"}),Effect::Edit);
    add("zerix_live_history","Undo or redo one shared desktop assembly change. Requires direct-edit permission. Check state before retrying.",
        object({{"revision",revision},{"action",str("History operation.",{"undo","redo"})}},
               {"revision","action"}),Effect::Edit);
}
}
