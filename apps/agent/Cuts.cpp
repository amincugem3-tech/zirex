#include "Agent.h"
#include "adapters/Parameters.h"
#include <algorithm>
#include <stdexcept>
#include <QSet>

namespace zx::ai {
namespace {
const QStringList cutKinds{"Hole","Pocket","Slot"};

void require(bool ok,const QString& error){
    if(!ok)throw std::runtime_error(error.toStdString());
}

Assembly load(Context& ctx,const Json& args){
    const auto input=args["input"].toString();
    require(input.endsWith(".zasm",Qt::CaseInsensitive),"Select a workspace .zasm assembly.");
    auto assembly=loadAssembly(ctx.input(input));
    require(args["id"].toInt()<=int(assembly.parts.size()),"Unknown component ID.");
    return assembly;
}

bool supported(const Feature& feature){
    return feature.kind==Kind::Plate||feature.kind==Kind::Sketch;
}

Json describe(const Assembly& assembly,const Build& model,int index){
    const auto& part=assembly.parts.at(index);
    const auto& feature=part.shape;
    const auto volume=model.local.at(index)->volume;
    double baseVolume=volume;
    if(!feature.cuts.empty()){
        // Preserve the sketch and any original stock holes. Only remove the
        // ordered operations to measure the material they actually removed.
        auto blank=feature;
        blank.cuts.clear();
        baseVolume=makeFeature(blank).volume;
    }
    QJsonArray fields,anchors;
    for(const auto& cut:feature.cuts){
        if(cut.suppressed)continue;
        const auto key=QString::fromStdString(cut.key);
        anchors.append("CutTop."+key);
        anchors.append("CutFloor."+key);
    }
    for(const auto& key:parameterFields(feature))
        if(key.startsWith("cut."))fields.append(key);
    return {{"id",index+1},{"name",part.name},{"kind",kinds().at(int(feature.kind))},
            {"unit","mm"},{"cuts",cutRows(feature)},{"bindings",bindingRows(part)},{"linkFields",fields},{"anchors",anchors},
            {"availableKinds",supported(feature)?QJsonArray::fromStringList(cutKinds):QJsonArray{}},
            {"baseVolumeMm3",baseVolume},{"volumeMm3",volume},{"removedVolumeMm3",baseVolume-volume},
            {"massG",volume*part.density/1000.},{"assemblyMassG",model.mass}};
}

void dimensions(CutFeature& cut,const Json& action,const std::vector<Binding>& bindings){
    const auto prefix="cut."+QString::fromStdString(cut.key)+".";
    if(cut.kind==CutKind::Hole)
        require(!action.contains("length")&&!action.contains("angle"),"A Hole has no length or angle.");
    auto set=[&](const QString& name,double& value){
        if(!action.contains(name))return;
        for(const auto& binding:bindings)
            require(binding.field!=prefix+name,"Edit "+prefix+name+" through zerix_configure or remove its binding first.");
        value=action[name].toDouble();
    };
    set("x",cut.x);
    set("y",cut.y);
    set("width",cut.width);
    set("length",cut.length);
    set("angle",cut.angle);
    set("depth",cut.depth);
}

Json edit(Component& part,const Json& action){
    auto& cuts=part.shape.cuts;
    const auto op=action["op"].toString(),key=action["key"].toString();
    const auto id=key.toStdString();
    const auto it=std::find_if(cuts.begin(),cuts.end(),[&](const CutFeature& c){return c.key==id;});
    Json change{{"op",op},{"key",key}};
    int position=0;
    if(op=="add"){
        require(it==cuts.end(),"Duplicate cut key.");
        require(cuts.size()<32,"Use at most 32 cuts per component.");
        require(action.contains("kind"),"Adding a cut requires kind.");
        position=action["position"].toInt(int(cuts.size())+1);
        require(position<=int(cuts.size())+1,"Insert within the history or at the end.");
        CutFeature cut;
        cut.key=id;
        cut.kind=CutKind(cutKinds.indexOf(action["kind"].toString()));
        cut.suppressed=action["suppressed"].toBool();
        dimensions(cut,action,part.bindings);
        cuts.insert(cuts.begin()+(position-1),cut);
    }else{
        require(it!=cuts.end(),"Unknown cut key.");
        position=int(it-cuts.begin())+1;
        change["fromPosition"]=position;
        change["before"]=cutRows(part.shape).at(position-1);
        if(op=="remove"){
            require(action.size()==2,"Use only op and key for remove.");
            const auto prefix="cut."+key+".";
            for(const auto& binding:part.bindings)
                require(!binding.field.startsWith(prefix),"Remove the cut's bindings through zerix_configure first.");
            cuts.erase(it);
            return change;
        }
        if(op=="suppress"){
            require(action.size()==3&&action.contains("suppressed"),"Use suppressed:true to disable or false to restore.");
            it->suppressed=action["suppressed"].toBool();
        }else if(op=="move"){
            require(action.size()==3&&action.contains("position"),"Set the new one-based position.");
            position=action["position"].toInt();
            require(position<=int(cuts.size()),"Position exceeds the length of the history.");
            const auto moved=*it;
            cuts.erase(it);
            cuts.insert(cuts.begin()+(position-1),moved);
        }else{
            require(op=="update"&&action.size()>2&&!action.contains("kind")&&!action.contains("position")
                    &&!action.contains("suppressed"),"An update needs one or more dimensions or an angle.");
            dimensions(*it,action,part.bindings);
        }
    }
    change["toPosition"]=position;
    change["after"]=cutRows(part.shape).at(position-1);
    return change;
}

Json machine(Context& ctx,const Json& args){
    const auto output=args["output"].toString();
    require(output.endsWith(".zasm",Qt::CaseInsensitive),"Choose a new .zasm output.");
    auto assembly=load(ctx,args);
    const int index=args["id"].toInt()-1;
    auto& part=assembly.parts.at(index);
    require(supported(part.shape),"Choose a Plate or extruded Sketch component.");
    auto before=rebuild(assembly);
    // A remove/add pair must never redirect an existing mate to a new cut.
    QSet<QString> removed;
    QJsonArray changes;
    for(auto item:args["actions"].toArray()){
        const auto action=item.toObject();
        try{
            const auto op=action["op"].toString(),key=action["key"].toString();
            if(op=="add")require(!removed.contains(key),"Choose a fresh key. Removed keys are reserved until this edit is saved.");
            changes.append(edit(part,action));
            if(op=="remove")removed.insert(key);
        }catch(const std::exception& e){
            throw std::runtime_error(QString("Action %1 (%2): %3").arg(changes.size()+1)
                                     .arg(action["key"].toString(),QString::fromUtf8(e.what())).toStdString());
        }
    }
    // A multi-edit can temporarily put a slot outside the body. Only publish
    // after replaying the complete final history and validating the assembly.
    auto after=rebuild(assembly,&before);
    auto result=describe(assembly,after,index);
    result["changes"]=changes;
    result["beforeVolumeMm3"]=before.local.at(index)->volume;
    result["beforeMassG"]=before.local.at(index)->volume*part.density/1000.;
    saveAssembly(assembly,ctx.output(output));
    return result;
}

Json range(Json type,double low,double high){
    type["minimum"]=low;
    type["maximum"]=high;
    return type;
}
} // namespace

void addCuts(Registry& r){
    const auto input=str("Source workspace .zasm.");
    const auto id=range(integer("Component ID, starting at 1."),1,96);
    auto key=str("Stable, case-sensitive cut identifier, unique within this component. Do not reuse removed keys in the same call.");
    key["pattern"]="^[A-Za-z_][A-Za-z0-9_]{0,31}$";
    key["maxLength"]=32;
    const auto action=object({
        {"op",str("Supply kind on add, dimensions on update, position on move, suppressed on suppress, only key on remove.",
                  {"add","update","remove","move","suppress"})},
        {"key",key},{"kind",str("Immutable cut type. Pocket is rectangular. Slot has round ends.",cutKinds)},
        {"x",range(num("Center X in local mm. Default 0."),-10000,10000)},
        {"y",range(num("Center Y in local mm. Default 0."),-10000,10000)},
        {"width",range(num("Hole diameter or transverse width in mm. Default 8."),.1,10000)},
        {"length",range(num("Pocket or Slot overall length along X before rotation, mm. Slot length must exceed width. Default 20."),.1,10000)},
        {"depth",range(num("0 through all (default), otherwise at least 0.1 mm down from the top and less than stock height."),0,10000)},
        {"angle",range(num("Pocket or Slot rotation counterclockwise about local Z in degrees. Default 0."),-360,360)},
        {"position",range(integer("One-based final position, optional on add (default append)."),1,32)},
        {"suppressed",boolean("True disables this cut without deleting it. Default false on add.")}
    },{"op","key"});
    r.add("zerix_features","Read one component's ordered cuts, available kinds, stable link fields for zerix_configure, "
          "active CutTop.<key> and CutFloor.<key> anchors for measurement and mates, "
          "base and final volumes in mm3, removed volume and component and assembly mass in g.",
          object({{"input",input},{"id",id}},{"input","id"}),Effect::Read,[](Context& ctx,const Json& args){
        const auto assembly=load(ctx,args);
        return describe(assembly,rebuild(assembly),args["id"].toInt()-1);
    });
    r.add("zerix_machine","Edit a Plate or extruded Sketch in a new assembly copy. Apply actions in order by key. "
          "Rebuild the final history of up to 32 cuts before saving. Use zerix_configure for linked fields. "
          "Returns changes, component volume in mm3 and mass in g.",
          object({{"input",input},{"id",id},{"output",str("New workspace .zasm.")},{"actions",array(action,1,64)}},
                 {"input","id","output","actions"}),Effect::Publish,machine);
}
} // namespace zx::ai
