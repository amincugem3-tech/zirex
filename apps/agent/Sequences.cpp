#include "Agent.h"
#include "adapters/Sequence.h"
#include "adapters/Sweep.h"
#include "adapters/Guard.h"
#include "adapters/Audit.h"
#include "adapters/Exchange.h"
#include "adapters/SceneGlb.h"
#include <QFileInfo>
#include <stdexcept>

namespace zx::ai {
namespace {
Json bounded(Json field,double lo,double hi){
    field["minimum"]=lo;field["maximum"]=hi;return field;
}
Assembly source(Context& c,const Json& args){
    const auto path=c.input(args["input"].toString());
    if(QFileInfo(path).suffix().toLower()!="zasm")throw std::runtime_error("Choose a .zasm assembly.");
    return loadAssembly(path);
}
Sequence readClip(const Assembly& a,Context& c,const Json& args,QString& digest){
    if(!args.contains("clip")){
        if(args.contains("expectedClipSha256"))throw std::runtime_error("Provide a clip with its expected hash.");
        return defaultSequence(a);
    }
    const auto path=c.input(args["clip"].toString());
    digest=sha256(path);
    if(args.contains("expectedClipSha256")&&digest!=args["expectedClipSha256"].toString().toLower())
        throw std::runtime_error("Stale motion file. Read the updated sequence first.");
    return loadSequence(a,path);
}
Json keyframes(Context& c,const Json& args){
    const auto a=source(c,args);
    Sequence seq;
    const auto seconds=args["seconds"].toDouble(4.);
    if(args.contains("tracks")){
        seq.seconds=seconds;
        for(auto item:args["tracks"].toArray()){
            const auto row=item.toObject();
            MotionTrack track{row["joint"].toInt()-1,{}};
            for(auto entry:row["keys"].toArray()){
                const auto key=entry.toObject();
                track.keys.push_back({key["time"].toDouble(),key["value"].toDouble()});
            }
            seq.tracks.push_back(std::move(track));
        }
    }else{
        seq=defaultSequence(a);
        if(args.contains("seconds")){
            for(auto& track:seq.tracks)
                for(auto& key:track.keys)key.time=key.time==seq.seconds?seconds:(key.time/seq.seconds)*seconds;
            seq.seconds=seconds;
        }
    }
    auto result=sequenceJson(a,seq);
    rebuild(a);
    saveSequence(a,seq,c.output(args["output"].toString()));
    return result;
}
Json sequence(Context& c,const Json& args){
    const auto a=source(c,args);
    QString hash;
    const auto seq=readClip(a,c,args,hash);
    auto result=sequenceJson(a,seq);
    const auto ext=QFileInfo(args["output"].toString()).suffix().toLower();
    if(args.contains("time")){
        const auto time=args["time"].toDouble();
        const auto pose=sequencePose(a,seq,time);
        result["pose"]=assemblyStats(pose,rebuild(pose));
        result["time"]=time;
        if(args.contains("output")){
            if(ext!="zasm")throw std::runtime_error("Use .zasm when saving a single pose.");
            saveAssembly(pose,c.output(args["output"].toString()));
        }
    }else if(args.contains("output")){
        if(ext!="glb")throw std::runtime_error("Choose .glb for the sequence or specify time for a .zasm pose.");
        writeSequenceGlb(a,rebuild(a),seq,nativePath(c.output(args["output"].toString())));
        result["mimeType"]="model/gltf-binary";
    }
    if(!hash.isEmpty())result["clipSha256"]=hash;
    return result;
}
Json audit(Context& c,const Json& args){
    const auto model=source(c,args);
    QString hash;
    const auto seq=readClip(model,c,args,hash);
    AuditOptions options;
    options.scope=args["scope"].toString(options.scope);
    for(const auto& id:args["groupA"].toArray())options.groupA.push_back(id.toInt());
    for(const auto& id:args["groupB"].toArray())options.groupB.push_back(id.toInt());
    options.clearanceMm=args["clearanceMm"].toDouble(options.clearanceMm);
    options.toleranceMs=args["toleranceMs"].toDouble(options.toleranceMs);
    options.pairBudget=args["pairBudget"].toInt(options.pairBudget);
    options.budget=args["budget"].toInt(options.budget);
    auto result=motionAudit(model,seq,options);
    if(!hash.isEmpty())result["clipSha256"]=hash;
    if(args.contains("output")){
        result["inputSha256"]=sha256(c.input(args["input"].toString()));
        saveAudit(result,c.output(args["output"].toString()));
        result["mimeType"]="application/json";
    }
    // A 96-part assembly has up to 4560 rows. Keep the saved audit complete
    // even when a caller requests a smaller reply for a model context.
    if(args["summaryOnly"].toBool()){
        result.remove("rows");
        result["rowsOmitted"]=true;
    }
    return result;
}
Json guard(Context& c,const Json& args){
    const auto model=source(c,args);
    QString hash;
    const auto seq=readClip(model,c,args,hash);
    auto result=motionGuard(model,seq,args["a"].toInt(),args["b"].toInt(),
                            args["clearanceMm"].toDouble(0),args["toleranceMs"].toDouble(1),
                            args["budget"].toInt(512));
    if(!hash.isEmpty())result["clipSha256"]=hash;
    if(args.contains("output")){
        result["inputSha256"]=sha256(c.input(args["input"].toString()));
        saveGuard(result,c.output(args["output"].toString()));
        result["mimeType"]="application/json";
    }
    return result;
}
Json sweep(Context& c,const Json& args){
    const auto a=source(c,args);
    QString hash;
    const auto seq=readClip(a,c,args,hash);
    auto result=motionSweep(a,seq,args["samples"].toInt(17),args["clearanceMm"].toDouble(.2));
    if(!hash.isEmpty())result["clipSha256"]=hash;
    if(args.contains("output")){
        const auto path=c.output(args["output"].toString());
        result["inputSha256"]=sha256(c.input(args["input"].toString()));
        writeSweepReport(result,path);
        result["mimeType"]=path.endsWith(".csv",Qt::CaseInsensitive)?"text/csv":"application/json";
    }
    return result;
}
Json trace(Context& c,const Json& args){
    const auto a=source(c,args);
    QString hash;
    const auto seq=readClip(a,c,args,hash);
    auto result=sequenceReport(a,seq,args["id"].toInt()-1,args["samples"].toInt(41),args["other"].toInt()-1);
    if(args.contains("output")){
        writeSequenceReport(result,c.output(args["output"].toString()));
        result["mimeType"]="text/csv";
    }
    if(!hash.isEmpty())result["clipSha256"]=hash;
    return result;
}
}

void addSequences(Registry& r){
    const auto input=str("Workspace .zasm assembly.");
    const auto key=object({{"time",bounded(num("Seconds, keys at least 0.001 s apart."),0,120)},
                           {"value",num("Absolute joint position in degrees or mm within its limits.")}},
                          {"time","value"});
    const auto lane=object({{"joint",bounded(integer("Distinct hinge or slider ID."),1,96)},
                            {"keys",array(key,2,64)}},{"joint","keys"});
    r.add("zerix_keyframes","Create a motion file with linear joint tracks. Begin at 0 and end at seconds. "
          "Omit tracks to time-scale the default cycle for up to 16 joints.",
          object({{"input",input},{"seconds",bounded(num("Seconds. Defaults to the preset duration, or 4 for explicit tracks."),.1,120)},
                  {"tracks",array(lane,1,16)},{"output",str("New .zmotion motion file.")}},
                 {"input","output"}),Effect::Publish,keyframes);
    auto hash=str("Optional SHA-256 of the .zmotion file. Requires clip.");
    hash["pattern"]="^[0-9a-fA-F]{64}$";
    Json common{{"input",input},{"clip",str("Optional workspace .zmotion file. Omit for the preset cycle (1.2 s for dash and shuttle, otherwise 4 s).")},
                {"expectedClipSha256",hash}};
    auto pair=common;
    pair["a"]=bounded(integer("First component ID, one-based."),1,96);
    pair["b"]=bounded(integer("Different second component ID, one-based."),1,96);
    pair["clearanceMm"]=bounded(num("Find contact or a gap at or below this threshold in mm. Default 0."),0,1000);
    pair["toleranceMs"]=bounded(num("Requested first-breach time bracket in milliseconds. Default 1."),.01,100);
    pair["budget"]=bounded(integer("Maximum number of solid measurements. Default 512."),8,4096);
    r.add("zerix_guard","Find the first clearance breach for one pair with adaptive rigid motion bounds. "
          "Violation has a measured firstHit in seconds. Inspect possibleFrom and resolved. "
          "Unresolved never implies clearance. Clear applies only to this pair and motion.",
          object(pair,{"input","a","b"}),Effect::Read,guard);
    pair["output"]=str("New .json report including time bracket, measured gaps and volumes.");
    r.add("zerix_guard_export","Save the first-breach search for one pair. Check status and resolved before "
          "using firstHit in seconds. Unresolved requires review.",
          object(pair,{"input","a","b","output"}),Effect::Publish,guard);
    auto review=common;
    review["scope"]=str("Default moving checks pairs with relative motion tracks. All includes fixed contacts. "
                        "Cross requires both groups and checks all pairs between them.",{"moving","all","cross"});
    auto group=array(bounded(integer("Distinct one-based component ID."),1,96),1,95);
    group["description"]="Only for cross. Group A and group B must be nonempty and disjoint.";
    review["groupA"]=group;
    review["groupB"]=group;
    review["clearanceMm"]=pair["clearanceMm"];
    review["toleranceMs"]=bounded(num("Requested first-breach time bracket in milliseconds. Default 0.1."),.01,100);
    review["pairBudget"]=bounded(integer("Maximum measurements per pair. Default 512."),8,4096);
    review["budget"]=bounded(integer("Maximum measurements across all pairs. Default 8192."),8,100000);
    review["summaryOnly"]=boolean("Omit per-pair rows from the reply to reduce context size. Default false. "
                                  "Any saved report still contains all selected rows.");
    r.add("zerix_audit","Adaptively check clearance across multiple pairs. firstA and firstB identify the earliest "
          "measured breach at firstHit in seconds. Check resolved for the time bracket and complete for coverage. "
          "Unresolved never implies clearance. Use zerix_guard to inspect a pair.",
          object(review,{"input"}),Effect::Read,audit);
    review["output"]=str("New .json report with all selected pairs and source hashes.");
    r.add("zerix_audit_export","Save a multi-pair motion audit. Review selected, complete and errors before drawing "
          "conclusions. Only use firstHit in seconds when status is Violation. Check resolved and possibleFrom.",
          object(review,{"input","output"}),Effect::Publish,audit);
    auto scan=common;
    scan["samples"]=bounded(integer("Equally spaced poses including both endpoints. Default 17."),2,121);
    scan["clearanceMm"]=bounded(num("Report near gaps up to this many mm. Default 0.2."),0,1000);
    r.add("zerix_sweep","Measure all pairs across a clip. Counts are pair-sample observations. "
          "Each event groups consecutive samples and identifies its worst time. Inspect complete, errors "
          "and truncated. Only the first 2000 prioritized events are returned. Intervening collisions can be missed.",
          object(scan,{"input"}),Effect::Read,sweep);
    scan["output"]=str("New .csv event list or .json report.");
    r.add("zerix_sweep_export","Export a sampled all-pair motion report. Up to 2000 events. Check complete and "
          "truncated. Measurements do not certify clearance between samples.",
          object(scan,{"input","output"}),Effect::Publish,sweep);
    auto render=common;
    render["time"]=bounded(num("Optional time in seconds within the clip. Returns an editable assembly pose."),0,120);
    r.add("zerix_sequence","Read the matched motion tracks and optionally inspect the full assembly at time.",
          object(render,{"input"}),Effect::Read,sequence);
    render["output"]=str("New .glb animation without time or new .zasm assembly at time.");
    r.add("zerix_sequence_export","Animate nested hinges and sliders in one GLB, or supply time to save a single editable pose.",
          object(render,{"input","output"}),Effect::Publish,sequence);
    common["id"]=bounded(integer("Component whose local origin to trace in world coordinates."),1,96);
    common["other"]=bounded(integer("Optional different component for pair gap and intersection volume."),1,96);
    common["samples"]=bounded(integer("Uniform time samples including endpoints. Default 41."),2,121);
    r.add("zerix_trace","Trace the component origin in mm and optionally measure pair clearance at each sample. "
          "Sampling can miss motion and collisions.",object(common,{"input","id"}),Effect::Read,trace);
    common["output"]=str("New .csv trajectory file.");
    r.add("zerix_trace_export","Save the sampled path and optional pair measurements as CSV. Sampling can miss collisions.",
          object(common,{"input","id","output"}),Effect::Publish,trace);
}
}
