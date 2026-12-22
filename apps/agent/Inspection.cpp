#include "VariantTools.h"
#include "adapters/Reports.h"
#include "adapters/Clash.h"
#include "adapters/MassProperties.h"
#include "adapters/TravelStudy.h"
#include <QJsonDocument>
#include <QSaveFile>
#include <cmath>

namespace zx::ai {
namespace {
Assembly load(Context& c,QString file){
    if(!file.endsWith(".zasm",Qt::CaseInsensitive))throw std::runtime_error("Select a .zasm assembly.");
    return loadAssembly(c.input(file));
}
Json measure(Context& c,const Json& args){
    auto a=load(c,args["input"].toString());auto b=rebuild(a);
    auto point=[&](const Json& p){
        auto anchor=p["anchor"].toString("Origin");
        if(p.contains("hole")&&anchor!="Hole"&&anchor!="HoleTop")
            throw std::runtime_error("Choose Hole or HoleTop for a hole index.");
        auto delta=p["offset"].toArray();
        Vec shift{};
        if(!delta.isEmpty())shift={delta.at(0).toDouble(),delta.at(1).toDouble(),delta.at(2).toDouble()};
        return worldAnchor(a,b,p["id"].toInt()-1,anchor,p["hole"].toInt(1)-1,shift);
    };
    auto u=point(args["from"].toObject()),v=point(args["to"].toObject());
    Vec d{v.x-u.x,v.y-u.y,v.z-u.z};
    auto xyz=[](Vec p){return QJsonArray{p.x,p.y,p.z};};
    return {{"fromMm",xyz(u)},{"toMm",xyz(v)},{"deltaMm",xyz(d)},{"distanceMm",std::hypot(d.x,d.y,d.z)}};
}
Json compare(Context& c,const Json& args){
    auto a=load(c,args["input"].toString());
    auto second=args["candidate"].toString();
    auto b=load(c,second);
    auto before=rebuild(a),after=rebuild(b,&before);
    QJsonArray changes;
    for(size_t i=0;i<std::max(a.parts.size(),b.parts.size());++i){
        auto detail=componentChanges(a,before,b,after,i);
        if(detail.isEmpty())continue;
        Json row{{"slot",int(i+1)},{"change",detail}};
        if(i<a.parts.size())row["before"]=a.parts[i].name;
        if(i<b.parts.size())row["after"]=b.parts[i].name;
        changes.append(row);
    }
    return {{"changes",changes},{"equationChanges",equationChanges(a,b)},{"beforeTitle",a.title},{"afterTitle",b.title},
            {"massBeforeG",before.mass},{"massAfterG",after.mass},{"massChangeG",after.mass-before.mass},
            {"candidateSha256",sha256(c.input(second))}};
}
Json report(Context& c,const Json& args){
    auto a=load(c,args["input"].toString());auto b=rebuild(a);
    auto kind=args["report"].toString();
    auto name=args["output"].toString();
    bool csv=name.endsWith(".csv",Qt::CaseInsensitive);
    if((!csv&&!name.endsWith(".json",Qt::CaseInsensitive))||(csv&&kind=="mass"))
        throw std::runtime_error("Choose JSON for mass, JSON or CSV for scan, study and variants.");
    if(kind!="scan"&&args.contains("limitMm"))throw std::runtime_error("limitMm applies to scan only.");
    for(auto key:{"joint","moving","fixed","samples"})
        if(kind!="study"&&args.contains(key))throw std::runtime_error("Joint and sample options require study.");
    if(kind!="variants"&&(args.contains("pair")||args.contains("variants")))
        throw std::runtime_error("Pair and variants options require a variants report.");
    const auto path=c.output(name);
    Json data;
    if(kind=="mass")data=massProperties(a,b);
    else if(kind=="variants"){
        data=variantResults(a,args);
        if(csv)writeVariantsCsv(path,data);
    }else if(kind=="scan"){
        data=scanAssembly(a,b,args["limitMm"].toDouble(.2));
        if(!data["complete"].toBool())throw std::runtime_error("Incomplete scan. Use zerix_scan to inspect errors.");
        if(csv)writeScanCsv(a,data,path);
    }else{
        data=travelStudy(a,b,args["joint"].toInt()-1,args["moving"].toInt()-1,
                         args["fixed"].toInt()-1,args["samples"].toInt(12));
        if(csv)writeStudyCsv(path,data);
    }
    if(!csv){
        data["inputSha256"]=sha256(c.input(args["input"].toString()));
        data["report"]=kind;
        QSaveFile out(path);
        auto bytes=QJsonDocument(data).toJson();
        if(!out.open(QIODevice::WriteOnly)||out.write(bytes)!=bytes.size()||!out.commit())
            throw std::runtime_error("Cannot save the analysis report.");
    }
    Json result{{"report",kind},{"mimeType",csv?"text/csv":"application/json"}};
    if(kind=="variants")for(auto key:{"complete","succeeded","failed"})result[key]=data[key];
    return result;
}
}
void addInspection(Registry& r){
    auto input=str("Saved assembly .zasm.");
    auto id=integer("1-based component number.");id["minimum"]=1;id["maximum"]=96;
    auto hole=integer("1-based hole index, default 1.");hole["minimum"]=1;hole["maximum"]=64;
    auto offset=num();offset["minimum"]=-1e6;offset["maximum"]=1e6;
    auto point=object({{"id",id},{"hole",hole},{"offset",array(offset,3,3)},
                       {"anchor",str("Default Origin. Center and side anchors use local bounding boxes.",
                               {"Origin","Center","Top","Bottom","Left","Right","Front","Back",
                                "Hole","HoleTop","Shoulder","Inlet","Outlet"})}},{"id"});
    r.add("zerix_measure","Measure two design points after placement. Each optional XYZ offset in mm is local to the specified component. Returns global coordinates and distance. For surface clearance use zerix_pair.",
          object({{"input",input},{"from",point},{"to",point}},{"input","from","to"}),false,measure);
    r.add("zerix_compare","Compare two assembly revisions by list position, including motion of attached parts, mass, named parameters and formula bindings. Reordering also counts as changes.",
          object({{"input",input},{"candidate",input}},{"input","candidate"}),false,compare);
    auto samples=integer("Sample count for study, default 12.");samples["minimum"]=2;samples["maximum"]=61;
    auto limit=num("Clearance limit for scan in mm, default 0.2.");limit["minimum"]=0;limit["maximum"]=1000;
    Json properties{{"input",input},{"report",str("Analysis type.",{"scan","study","mass","variants"})},
                    {"output",str("New .json or .csv file.")},{"limitMm",limit},{"joint",id},
                    {"moving",id},{"fixed",id},{"samples",samples}};
    const auto options=variantProperties();
    for(auto it=options.begin();it!=options.end();++it)properties[it.key()]=it.value();
    r.add("zerix_report","Save an analysis report. Study requires joint, moving and fixed IDs. It only checks sampled positions. "
          "For variants pass the same variants and optional pair as zerix_variants. Failed candidates remain in the report. "
          "CSV is available for scan, study and variants.",
          object(properties,{"input","report","output"}),true,report);
}
}
