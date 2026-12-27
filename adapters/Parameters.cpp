#include "Parameters.h"
#include <QHash>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <stdexcept>

namespace zx {
namespace {
void require(bool ok,const QString& message) {
    if(!ok)throw std::runtime_error(message.toStdString());
}

// Only lengths are bindable. The solid builders perform additional checks
// involving more than one field, e.g. whether a bore fits inside a shaft.
using Member=double Feature::*;
struct Dimension {
    const char* name;
    Member member;
    std::initializer_list<Kind> kinds;
    double minimum=0,maximum=10000;
    bool applies(Kind kind) const {
        return std::find(kinds.begin(),kinds.end(),kind)!=kinds.end();
    }
};
using enum Kind;
const Dimension dimensions[]{
    {"length",&Feature::length,{Plate,Cylinder,Flange,Bolt,Nut,Shaft,Loft,Sheet},.1},
    {"width",&Feature::width,{Plate,Loft,Sheet},.1},
    {"height",&Feature::height,{Plate,Cylinder,Flange,Bolt,Nut,Gear,Sketch,Shaft,Loft,Sheet},.1},
    {"fillet",&Feature::fillet,{Plate}},
    {"bore",&Feature::bore,{Cylinder,Flange,Nut,Gear,Shaft}},
    {"diameter",&Feature::diameter,{Plate,Flange,Gear}},
    {"pitch",&Feature::pitch,{Plate,Flange,Gear}},
    {"hub",&Feature::hub,{Flange,Bolt,Shaft}},
    {"rise",&Feature::rise,{Flange,Bolt,Shaft}},
    {"module",&Feature::module,{Gear},.1,50},
    {"midX",&Feature::midX,{Loft},.1},
    {"midY",&Feature::midY,{Loft},.1},
    {"endX",&Feature::endX,{Loft},.1},
    {"endY",&Feature::endY,{Loft},.1},
    {"shiftX",&Feature::shiftX,{Loft},-10000},
    {"shiftY",&Feature::shiftY,{Loft},-10000},
    {"wall",&Feature::wall,{Loft}}
};
const Dimension& dimension(Kind kind,const QString& field) {
    for(const auto& d:dimensions)
        if(d.applies(kind)&&field==d.name)return d;
    throw std::runtime_error(("Unsupported dimension '"+field.left(32)+"' on "+kinds().value(int(kind))+".").toStdString());
}

bool initial(QChar c) {
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';
}
bool digit(QChar c) {return c>='0'&&c<='9';}
bool identifier(QChar c) {return initial(c)||digit(c);}

// Use two bounded stacks for arithmetic. Only named references call back
// into the resolver, so grouping and unary signs cannot deepen its recursion.
template<class Lookup>
double evaluate(const QString& text,const QString& label,Lookup lookup) {
    require(!text.isEmpty()&&text.size()<=160,label+" needs an expression of 1 to 160 characters.");
    int i=0;
    auto peek=[&]{return i<text.size()?text.at(i):QChar();};
    auto syntax=[&](bool ok){
        if(!ok)throw std::runtime_error(QString("%1 has invalid syntax at character %2.").arg(label).arg(i+1).toStdString());
    };
    std::vector<double> numbers;
    std::vector<char> ops;
    auto priority=[](char op){return op=='('?0:op=='+'||op=='-'?1:2;};
    auto reduce=[&]{
        const char op=ops.back();
        ops.pop_back();
        syntax(op!='('&&numbers.size()>=2);
        double rhs=numbers.back();
        numbers.pop_back();
        double& lhs=numbers.back();
        switch(op){
        case '+':lhs+=rhs;break;
        case '-':lhs-=rhs;break;
        case '*':lhs*=rhs;break;
        case '/':
            require(std::abs(rhs)>=1.e-12,label+" divides by zero or a value smaller than 1e-12.");
            lhs/=rhs;
            break;
        }
        require(std::isfinite(lhs),label+" overflows the numeric range.");
    };
    bool operand=true;
    while(i<text.size()){
        const QChar c=peek();
        if(c.isSpace()){++i;continue;}
        if(operand){
            if(c=='+'||c=='-'||c=='('){
                if(c!='+')ops.push_back(c=='-'?'~':'(');
                ++i;
                continue;
            }
            const int start=i;
            if(initial(c)){
                while(identifier(peek()))++i;
                numbers.push_back(lookup(text.mid(start,i-start)));
            }else{
                syntax(digit(c)||c=='.');
                while(digit(peek()))++i;
                if(peek()=='.'){
                    ++i;
                    while(digit(peek()))++i;
                }
                if(peek()=='e'||peek()=='E'){
                    ++i;
                    if(peek()=='+'||peek()=='-')++i;
                    syntax(digit(peek()));
                    while(digit(peek()))++i;
                }
                bool ok=false;
                double n=text.mid(start,i-start).toDouble(&ok);
                syntax(ok&&std::isfinite(n));
                numbers.push_back(n);
            }
            operand=false;
        }else if(c==')'){
            while(!ops.empty()&&ops.back()!='(')reduce();
            syntax(!ops.empty());
            ops.pop_back();
            ++i;
        }else{
            syntax(c=='+'||c=='-'||c=='*'||c=='/');
            const char op=c.toLatin1();
            while(!ops.empty()&&priority(ops.back())>=priority(op))reduce();
            ops.push_back(op);
            ++i;
            operand=true;
        }
        while(!ops.empty()&&ops.back()=='~'){
            numbers.back()=-numbers.back();
            ops.pop_back();
        }
    }
    syntax(!operand);
    while(!ops.empty())reduce();
    syntax(numbers.size()==1);
    return numbers.front();
}

struct Values {
    const std::vector<Parameter>& parameters;
    QHash<QString,size_t> indices;
    enum State {Unseen,Visiting,Done};
    std::vector<State> states;
    std::vector<double> values;

    explicit Values(const std::vector<Parameter>& params):parameters(params) {
        require(params.size()<=64,"Use at most 64 named parameters.");
        states.resize(params.size(),Unseen);
        values.resize(params.size());
        for(size_t i=0;i<params.size();++i){
            const auto& name=params[i].name;
            require(!name.isEmpty()&&name.size()<=32&&initial(name.front())
                    &&std::all_of(name.begin(),name.end(),identifier),
                    "Use a 1 to 32 character parameter name starting with A-Z, a-z or _, followed by letters, digits or _.");
            require(!indices.contains(name),"Duplicate parameter '"+name+"'.");
            indices.insert(name,i);
        }
        for(size_t i=0;i<params.size();++i)resolve(i);
    }
    double expression(const QString& text,const QString& label) {
        return evaluate(text,label,[&](const QString& name){
            auto found=indices.constFind(name);
            require(found!=indices.cend(),label+" references unknown parameter '"+name+"'.");
            return resolve(found.value());
        });
    }
    double resolve(size_t i) {
        if(states[i]==Done)return values[i];
        const auto& p=parameters[i];
        require(states[i]!=Visiting,"Cyclic parameter reference at '"+p.name+"'.");
        states[i]=Visiting;
        double result=p.expression.isEmpty()?p.value:expression(p.expression,p.name);
        require(std::isfinite(result)&&std::abs(result)<=1.e6,p.name+" must be within ±1000000 mm.");
        states[i]=Done;
        return values[i]=result;
    }
};

bool dimensional(Rule rule) {
    return rule!=Rule::Horizontal&&rule!=Rule::Vertical;
}

// The same lookup handles discovery, read-only validation and the temporary
// feature used by a transaction. Numeric constraint IDs match the sketch UI.
template<class T> auto& fieldReference(T& f,const QString& field) {
    if(field.startsWith("constraint.")){
        bool ok=false;
        const int id=field.mid(11).toInt(&ok);
        require(ok&&isProfile(f.kind)&&id>=1&&id<=int(f.constraints.size())
                &&field=="constraint."+QString::number(id)&&dimensional(f.constraints[id-1].rule),
                "Choose a numeric sketch constraint, for example constraint.3.");
        return f.constraints[id-1].value;
    }
    if(field.startsWith("cut.")){
        const auto parts=field.split('.');
        require(parts.size()==3&&(f.kind==Kind::Plate||f.kind==Kind::Sketch),"Use cut.<key>.<field> on a plate or sketch.");
        for(auto& cut:f.cuts){
            if(QString::fromStdString(cut.key)!=parts[1])continue;
            if(parts[2]=="x")return (cut.x);
            if(parts[2]=="y")return (cut.y);
            if(parts[2]=="width")return (cut.width);
            if(parts[2]=="depth")return (cut.depth);
            if(parts[2]=="length"&&cut.kind!=CutKind::Hole)return (cut.length);
        }
        throw std::runtime_error(("Unknown cut or dimension '"+field.left(48)+"'.").toStdString());
    }
    return f.*dimension(f.kind,field).member;
}

// Resolve all driven values before solving a profile. Solving one dimension
// at a time would reject valid simultaneous edits to redundant constraints.
void checkOrUpdate(const Assembly& input,Assembly* target) {
    Values resolved(input.parameters);
    std::vector<std::pair<size_t,Feature>> pending;
    if(!target)for(size_t i=0;i<input.parameters.size();++i){
        const auto& p=input.parameters[i];
        require(std::abs(p.value-resolved.values[i])<=1.e-10,"Outdated value for derived parameter '"+p.name+"'.");
    }
    for(size_t i=0;i<input.parts.size();++i){
        const auto& part=input.parts[i];
        if(part.bindings.empty())continue;
        require(part.bindings.size()<=64,"Use at most 64 dimension bindings per component.");
        if(target)pending.emplace_back(i,part.shape);
        QSet<QString> seen;
        bool profile=false;
        for(const auto& link:part.bindings){
            require(link.field.size()<=48,"Invalid binding field.");
            const auto label=QString("#%1 %2").arg(i+1).arg(link.field);
            require(!seen.contains(link.field),label+" has duplicate bindings.");
            seen.insert(link.field);
            const double n=resolved.expression(link.expression,label);
            if(link.field.startsWith("constraint."))profile=true;
            else if(!link.field.startsWith("cut.")){
                const auto& d=dimension(part.shape.kind,link.field);
                require(n>=d.minimum&&n<=d.maximum,
                        label+QString(" must be within %1 to %2 mm.").arg(d.minimum).arg(d.maximum));
            }
            if(target)fieldReference(pending.back().second,link.field)=n;
            else require(std::abs(fieldReference(part.shape,link.field)-n)<=1.e-10,
                         label+" is driven by an expression. Edit the parameters or remove its binding first.");
        }
        const auto& f=target?pending.back().second:part.shape;
        if(!f.cuts.empty())validateCuts(f.cuts);
        if(profile){
            auto points=solveSketch(f.points,f.constraints).points;
            if(target)pending.back().second.points=std::move(points);
            else for(size_t j=0;j<points.size();++j)
                require(std::hypot(f.points[j].x-points[j].x,f.points[j].y-points[j].y)<1.e-7,
                        "Recompute the linked sketch before building this assembly.");
        }
    }
    if(!target)return;
    for(size_t i=0;i<input.parameters.size();++i)target->parameters[i].value=resolved.values[i];
    for(auto& [i,feature]:pending)target->parts[i].shape=std::move(feature);
}
} // namespace

QStringList parameterFields(Kind kind) {
    QStringList fields;
    for(const auto& d:dimensions)if(d.applies(kind))fields.append(d.name);
    return fields;
}
QStringList parameterFields(const Feature& feature) {
    auto result=parameterFields(feature.kind);
    if(isProfile(feature.kind))for(size_t i=0;i<feature.constraints.size();++i)
        if(dimensional(feature.constraints[i].rule))result.append("constraint."+QString::number(i+1));
    for(const auto& cut:feature.cuts){
        const auto prefix="cut."+QString::fromStdString(cut.key)+".";
        for(auto field:{"x","y","width","depth"})result.append(prefix+field);
        if(cut.kind!=CutKind::Hole)result.append(prefix+"length");
    }
    return result;
}
bool hasLinkedConstraints(const Component& c){
    return std::any_of(c.bindings.begin(),c.bindings.end(),[](const Binding& b){return b.field.startsWith("constraint.");});
}
const double& parameterFieldRef(const Feature& feature,const QString& field) {
    return fieldReference(feature,field);
}
double parameterField(const Feature& feature,const QString& field) {
    return parameterFieldRef(feature,field);
}
void updateParameters(Assembly& a) {checkOrUpdate(a,&a);}
void validateParameters(const Assembly& a) {checkOrUpdate(a,nullptr);}

Assembly machiningDemo(){
    Assembly a;
    a.title="Adjustable mounting plate";
    a.parameters={{"span",120,{}},{"breadth",78,{}},{"stock",16,{}},{"margin",12,{}},
                  {"drill",8,{}},{"slot_w",12,{}}};
    auto base=preset(Kind::Sketch);
    base.name="Milled base";base.rgb=0x377c96;
    auto& f=base.shape;
    f.points={{-60,-39},{60,-39},{60,39},{-60,39}};
    f.constraints={{Rule::FixX,0,0,-60},{Rule::FixY,0,0,-39},
                   {Rule::DeltaX,0,1,120},{Rule::DeltaY,0,3,78},
                   {Rule::Horizontal,0,1},{Rule::Vertical,1,2},
                   {Rule::Horizontal,2,3},{Rule::Vertical,3,0}};
    f.cuts={{"recess",CutKind::Pocket,0,0,44,72,5},{"guide",CutKind::Slot,0,0,12,48}};
    base.bindings={{"constraint.1","-span / 2"},{"constraint.2","-breadth / 2"},
                   {"constraint.3","span"},{"constraint.4","breadth"},{"height","stock"},
                   {"cut.recess.length","span - 4 * margin"},{"cut.recess.width","breadth - 34"},
                   {"cut.guide.length","span - 6 * margin"},{"cut.guide.width","slot_w"}};
    for(int i=0;i<4;i++){
        const auto key="mount"+QString::number(i+1);
        f.cuts.push_back({key.toStdString(),CutKind::Hole});
        const auto prefix="cut."+key+".";
        base.bindings.push_back({prefix+"x",i%2?"span/2 - margin":"margin - span/2"});
        base.bindings.push_back({prefix+"y",i<2?"margin - breadth/2":"breadth/2 - margin"});
        base.bindings.push_back({prefix+"width","drill"});
    }
    a.parts.push_back(std::move(base));
    for(int i=0;i<4;i++){
        auto bolt=preset(Kind::Bolt);
        bolt.name=QString("M6 fastener %1").arg(i+1);
        bolt.shape.length=6;bolt.shape.hub=10;bolt.shape.rise=4;
        bolt.rgb=0xe0a14d;
        bolt.parent=0;bolt.mate=3;bolt.source="Shoulder";bolt.target="CutTop.mount"+QString::number(i+1);
        bolt.bindings={{"height","stock + 4"}};
        a.parts.push_back(std::move(bolt));
    }
    updateParameters(a);
    return a;
}

Assembly parametersDemo() {
    Assembly a;
    a.title="Shaft and housing   /   Linked dimensions";
    a.parameters={{"shaft_d",24,{}},{"clearance",.15,{}},{"span",32,{}},
                  {"bore_d",0,"shaft_d + 2 * clearance"}};

    auto shaft=preset(Kind::Shaft);
    shaft.name="Output shaft";shaft.offset.z=-4;
    shaft.rgb=0x9eb7c9;
    shaft.bindings={{"length","shaft_d"},{"height","span + 8"},{"hub","shaft_d * 0.7"},{"rise","span / 3"}};
    a.parts.push_back(shaft);

    auto body=preset(Kind::Flange);
    body.name="Bearing housing";body.rgb=0x297797;
    body.bindings={{"bore","bore_d"},{"length","shaft_d + 72"},{"hub","shaft_d + 24"},
                   {"pitch","shaft_d + 50"},{"rise","span - 10"}};
    a.parts.push_back(body);

    auto washer=preset(Kind::Cylinder);
    washer.name="Bronze thrust washer";washer.rgb=0xe6a348;washer.density=8.8;
    washer.parent=1;washer.mate=1;washer.shape.height=4;
    washer.bindings={{"bore","bore_d"},{"length","shaft_d + 14"}};
    a.parts.push_back(washer);

    for(int i=0;i<body.shape.count;++i){
        auto bolt=preset(Kind::Bolt);
        bolt.name=QString("M8 fixing %1").arg(i+1);
        bolt.parent=1;bolt.mate=2;bolt.hole=i;bolt.offset.z=-8;
        bolt.shape.height=18;bolt.angles.z=30+i*60;
        a.parts.push_back(bolt);
    }
    updateParameters(a);
    return a;
}
}
