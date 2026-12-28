#include "Agent.h"
#include "adapters/Sequence.h"
#include "adapters/Sweep.h"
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
        for(auto& track:seq.tracks)
            for(auto& key:track.keys)key.time=key.time==seq.seconds?seconds:(key.time/seq.seconds)*seconds;
        seq.seconds=seconds;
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
          object({{"input",input},{"seconds",bounded(num("Clip duration, default 4."),.1,120)},
                  {"tracks",array(lane,1,16)},{"output",str("New .zmotion motion file.")}},
                 {"input","output"}),Effect::Publish,keyframes);
    auto hash=str("Optional SHA-256 of the .zmotion file. Requires clip.");
    hash["pattern"]="^[0-9a-fA-F]{64}$";
    Json common{{"input",input},{"clip",str("Optional workspace .zmotion file. Omit for the default 4 second cycle.")},
                {"expectedClipSha256",hash}};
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
