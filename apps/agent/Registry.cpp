#include "Agent.h"
#include <QRegularExpression>
#include <cmath>
#include <stdexcept>

namespace zx::ai {
namespace {
Json basic(QString type,QString description){
    Json s{{"type",type}};
    if(!description.isEmpty())s["description"]=description;
    return s;
}
}
Json object(Json properties,QStringList required){
    Json s{{"type","object"},{"properties",properties},{"additionalProperties",false}};
    if(!required.empty())s["required"]=QJsonArray::fromStringList(required);
    return s;
}
Json str(QString description,QStringList choices){
    Json s=basic("string",description);
    if(!choices.isEmpty())s["enum"]=QJsonArray::fromStringList(choices);
    return s;
}
Json num(QString d){return basic("number",d);}
Json integer(QString d){return basic("integer",d);}
Json boolean(QString d){return basic("boolean",d);}
Json array(Json items,int minimum,int maximum){
    return {{"type","array"},{"items",items},{"minItems",minimum},{"maxItems",maximum}};
}

void validate(const Json& schema,const QJsonValue& value,const QString& path){
    auto require=[&](bool ok,const QString& reason){
        if(!ok)throw std::runtime_error((path+" "+reason).toStdString());
    };
    auto type=schema["type"].toString();
    if(type=="object"){
        require(value.isObject(),"must be an object.");
        const auto fields=schema["properties"].toObject(),args=value.toObject();
        for(auto item:schema["required"].toArray())
            require(args.contains(item.toString()),"requires "+item.toString()+".");
        for(auto it=args.begin();it!=args.end();++it){
            require(fields.contains(it.key()),"contains unknown field "+it.key().left(80)+".");
            validate(fields[it.key()].toObject(),it.value(),path+"."+it.key());
        }
    }else if(type=="array"){
        require(value.isArray(),"must be an array.");
        auto entries=value.toArray();
        require(entries.size()>=schema["minItems"].toInt(0)&&entries.size()<=schema["maxItems"].toInt(100000),
                "has an invalid item count.");
        for(int i=0;i<entries.size();++i)
            validate(schema["items"].toObject(),entries[i],path+"["+QString::number(i)+"]");
    }else if(type=="string"){
        require(value.isString(),"must be a string.");
        auto text=value.toString();
        require(!text.contains(QChar(0)),"may not contain null characters.");
        auto len=text.toUcs4().size();
        require(len>=schema["minLength"].toInt(0)&&len<=schema["maxLength"].toInt(65536),
                "has an invalid length.");
        if(schema.contains("pattern"))
            require(QRegularExpression(schema["pattern"].toString()).match(text).hasMatch(),"has an invalid format.");
    }else if(type=="number"||type=="integer"){
        auto n=value.toDouble();
        require(value.isDouble()&&std::isfinite(n),"must be a finite number.");
        if(type=="integer")require(std::trunc(n)==n&&n>=-2147483648.&&n<=2147483647.,"must be a 32-bit integer.");
        if(schema.contains("minimum"))require(n>=schema["minimum"].toDouble(),"is below the minimum.");
        if(schema.contains("maximum"))require(n<=schema["maximum"].toDouble(),"exceeds the maximum.");
    }else if(type=="boolean")require(value.isBool(),"must be true or false.");
    else require(false,"has an unsupported schema.");
    if(schema.contains("enum"))require(schema["enum"].toArray().contains(value),"is not an allowed value.");
}

void Registry::add(QString name,QString description, Json schema,bool writes,Handler fn){
    add(name,description,schema,writes?Effect::Publish:Effect::Read,std::move(fn));
}
void Registry::add(QString name,QString description, Json schema,Effect effect,Handler fn){
    const bool publishes=effect==Effect::Publish;
    auto fields=schema["properties"].toObject();
    if(!name.startsWith("zerix_")||find(name)||description.isEmpty()||!fn||
        schema["type"]!="object"||publishes!=fields.contains("output")||
        (publishes&&!schema["required"].toArray().contains("output")))
        throw std::logic_error(("Invalid tool registration: "+name).toStdString());
    if(fields.contains("input")){
        const bool required=schema["required"].toArray().contains("expectedSha256");
        Json hash=str(required?"Required SHA-256 of input. A mismatch rejects the call before CAD processing.":
                               "Optional SHA-256 of input. A mismatch rejects the call before CAD processing.");
        hash["pattern"]="^[0-9a-fA-F]{64}$";
        fields["expectedSha256"]=hash;
        schema["properties"]=fields;
    }
    tools.push_back({name,description,schema,effect,std::move(fn)});
}
const Tool* Registry::find(const QString& name)const{
    for(auto& tool:tools)if(tool.name==name)return &tool;
    return nullptr;
}
QJsonArray Registry::list(bool readOnly)const{
    QJsonArray rows;
    for(auto& tool:tools){
        if(readOnly&&!tool.readOnly())continue;
        // Live view operations include removing an in-memory camera bookmark.
        Json annotations{{"readOnlyHint",tool.readOnly()},{"destructiveHint",tool.desktopChange()},
                         {"idempotentHint",tool.readOnly()},{"openWorldHint",false}};
        rows.append(Json{{"name",tool.name},{"description",tool.description},
                         {"inputSchema",tool.schema},{"annotations",annotations}});
    }
    return rows;
}
}
