#include "Agent.h"
#include "VariantTools.h"
#include <QSet>
#include <algorithm>
#include <stdexcept>

namespace zx::ai {
namespace {
void require(bool condition,const QString& message) {
    if(!condition)throw std::runtime_error(message.toStdString());
}

Assembly load(Context& ctx,const Json& args) {
    auto input=args["input"].toString();
    require(input.endsWith(".zasm",Qt::CaseInsensitive),"Choose a .zasm assembly.");
    return loadAssembly(ctx.input(input));
}

Json describe(const Assembly& assembly,int selected=0) {
    require(selected<=int(assembly.parts.size()),"Unknown component ID.");
    QJsonArray parts;
    for(int i=0;i<int(assembly.parts.size());++i){
        if(selected && selected!=i+1)continue;
        const auto& part=assembly.parts[i];
        Json fields;
        for(const auto& name:parameterFields(part.shape))
            fields[name]=parameterField(part.shape,name);
        QJsonArray bindings;
        for(const auto& link:part.bindings)
            bindings.append(Json{{"field",link.field},{"expression",link.expression},{"value",fields.value(link.field)}});
        parts.append(Json{{"id",i+1},{"name",part.name},{"kind",kinds().at(int(part.shape.kind))},
                          {"fields",fields},{"bindings",bindings}});
    }
    return {{"unit","mm"},{"parameters",parameterRows(assembly)},{"parts",parts}};
}

auto findParameter(Assembly& assembly,const QString& name) {
    auto& list=assembly.parameters;
    return std::find_if(list.begin(),list.end(),[&](const Parameter& p){return p.name==name;});
}

Json configure(Context& ctx,const Json& args) {
    auto output=args["output"].toString();
    require(output.endsWith(".zasm",Qt::CaseInsensitive),"Choose a new .zasm output.");
    require(args.contains("parameters")||args.contains("bindings"),"Supply parameter or binding changes.");
    auto assembly=load(ctx,args);
    QSet<QString> edited;
    for(auto item:args["parameters"].toArray()){
        const auto change=item.toObject();
        auto name=change["name"].toString();
        require(!edited.contains(name),"Update each parameter only once.");
        edited.insert(name);
        auto it=findParameter(assembly,name);
        require(change.size()==2,"Set exactly one of value, expression or remove:true for each parameter.");
        if(change.contains("remove")){
            require(change["remove"].toBool()&&it!=assembly.parameters.end(),"Use remove:true on an existing parameter.");
            assembly.parameters.erase(it);
        }else{
            Parameter next{name,change["value"].toDouble(),change["expression"].toString()};
            if(it==assembly.parameters.end())assembly.parameters.push_back(next);
            else *it=next;
        }
    }

    edited.clear();
    for(auto item:args["bindings"].toArray()){
        const auto change=item.toObject();
        int id=change["id"].toInt();
        require(id<=int(assembly.parts.size()),"Unknown component ID.");
        auto field=change["field"].toString();
        auto key=QString::number(id)+"."+field;
        require(!edited.contains(key),"Update each component field only once.");
        edited.insert(key);
        auto& list=assembly.parts[id-1].bindings;
        auto it=std::find_if(list.begin(),list.end(),[&](const Binding& b){return b.field==field;});
        require(change.size()==3,"Set exactly one of expression or remove:true for each binding.");
        if(change.contains("remove")){
            require(change["remove"].toBool()&&it!=list.end(),"Use remove:true on an existing binding.");
            list.erase(it);
        }else{
            auto expression=change["expression"].toString();
            if(it==list.end())list.push_back({field,expression});
            else it->expression=expression;
        }
    }

    // Resolve only the final graph. This allows forward references and
    // removing a parameter and all its dependents in the same transaction.
    updateParameters(assembly);
    auto model=rebuild(assembly);
    auto result=describe(assembly);
    addBuildMetrics(result,model);
    saveAssembly(assembly,ctx.output(output));
    return result;
}

Json variants(Context& ctx,const Json& args) {
    return variantResults(load(ctx,args),args);
}
} // namespace

Json variantResults(const Assembly& source,const Json& args){
    const auto pair=args["pair"].toObject();
    return evaluateVariants(source,args["variants"].toArray(),pair["a"].toInt(),pair["b"].toInt());
}

namespace {
Json inputName(){
    auto name=str("Case-sensitive ASCII parameter name.");
    name["pattern"]="^[A-Za-z_][A-Za-z0-9_]{0,31}$";
    name["maxLength"]=32;
    return name;
}
Json componentId(){
    auto id=integer("Component ID, starting at 1.");
    id["minimum"]=1;
    id["maximum"]=96;
    return id;
}
}

Json variantProperties(){
    const auto id=componentId();
    const auto name=inputName();
    auto value=num("Independent value in mm.");
    auto label=str("Unique variant label.");
    label["minLength"]=1;
    label["maxLength"]=64;
    auto overrideValue=object({{"name",name},{"value",value}},{"name","value"});
    auto candidate=object({{"name",label},{"values",array(overrideValue,1,64)}},{"name","values"});
    return {{"variants",array(candidate,1,16)},{"pair",object({{"a",id},{"b",id}},{"a","b"})}};
}

void addParameters(Registry& r) {
    auto input=str("Source .zasm in the workspace.");
    const auto id=componentId();
    const auto name=inputName();
    auto value=num("Independent value in mm.");
    auto expression=str("Arithmetic in mm with parameter names, numbers, parentheses and + - * /.");
    expression["minLength"]=1;
    expression["maxLength"]=160;
    auto remove=boolean("Use true to delete this entry instead of setting it.");
    auto field=str("Choose a field from zerix_parameters, e.g. height, constraint.3 or cut.guide.width.");
    field["minLength"]=1;
    field["maxLength"]=48;
    auto parameter=object({{"name",name},{"value",value},{"expression",expression},{"remove",remove}},{"name"});
    auto binding=object({{"id",id},{"field",field},{"expression",expression},{"remove",remove}},{"id","field"});

    r.add("zerix_parameters","Read named dimensions and their computed values in mm. Each part lists available "
          "fields and active bindings. constraint.N uses a one-based dimensional rule in zerix_definition. cut.KEY.FIELD uses the machining key. Use id to restrict the part list.",
          object({{"input",input},{"id",id}},{"input"}),Effect::Read,[](Context& ctx,const Json& args){
              return describe(load(ctx,args),args["id"].toInt());
          });
    r.add("zerix_configure","Rebuild a new assembly copy with named dimensions and linked fields. Supply parameters "
          "or bindings or both. Each parameter sets one of value, expression or remove:true. Each binding sets "
          "expression or remove:true. Unbinding keeps the existing dimension. Up to 64 named dimensions and 64 bindings per part. Solve linked sketch dimensions together.",
          object({{"input",input},{"output",str("New workspace .zasm.")},
                  {"parameters",array(parameter,1,128)},{"bindings",array(binding,1,6144)}},
                 {"input","output"}),Effect::Publish,configure);

    auto properties=variantProperties();
    properties["input"]=input;
    r.add("zerix_variants","Evaluate 1 to 16 independent sets of input values against the same assembly. "
          "Override only literal parameters. Compare mass, summed volume and world bounds. Optionally measure "
          "one pair's minimum gap and overlap. Check complete and each row's ok before using results. No files written.",
          object(properties,{"input","variants"}),
          Effect::Read,variants);
}
} // namespace zx::ai
