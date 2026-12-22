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
    {"length",&Feature::length,{Plate,Cylinder,Flange,Bolt,Nut,Shaft,Loft},.1},
    {"width",&Feature::width,{Plate,Loft},.1},
    {"height",&Feature::height,{Plate,Cylinder,Flange,Bolt,Nut,Gear,Sketch,Shaft,Loft},.1},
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

// First resolve the entire graph, then commit only scalar assignments.
// A bad expression in the final component cannot update an earlier component.
void checkOrUpdate(const Assembly& input,Assembly* target) {
    Values resolved(input.parameters);
    struct Assignment {size_t part;Member member;double value;};
    std::vector<Assignment> pending;
    if(!target)for(size_t i=0;i<input.parameters.size();++i){
        const auto& p=input.parameters[i];
        require(std::abs(p.value-resolved.values[i])<=1.e-10,"Outdated value for derived parameter '"+p.name+"'.");
    }
    for(size_t i=0;i<input.parts.size();++i){
        const auto& part=input.parts[i];
        require(part.bindings.size()<=20,"Use at most 20 dimension bindings per component.");
        QSet<QString> seen;
        for(const auto& link:part.bindings){
            const auto& d=dimension(part.shape.kind,link.field);
            const auto label=QString("#%1 %2").arg(i+1).arg(link.field);
            require(!seen.contains(link.field),label+" has duplicate bindings.");
            seen.insert(link.field);
            const double n=resolved.expression(link.expression,label);
            require(n>=d.minimum&&n<=d.maximum,
                    label+QString(" must be within %1 to %2 mm.").arg(d.minimum).arg(d.maximum));
            if(target)pending.push_back({i,d.member,n});
            else require(std::abs(part.shape.*d.member-n)<=1.e-10,
                         label+" is driven by an expression. Edit the parameters or remove its binding first.");
        }
    }
    if(!target)return;
    for(size_t i=0;i<input.parameters.size();++i)target->parameters[i].value=resolved.values[i];
    for(auto assignment:pending)target->parts[assignment.part].shape.*assignment.member=assignment.value;
}
} // namespace

QStringList parameterFields(Kind kind) {
    QStringList fields;
    for(const auto& d:dimensions)if(d.applies(kind))fields.append(d.name);
    return fields;
}
const double& parameterFieldRef(const Feature& feature,const QString& field) {
    return feature.*dimension(feature.kind,field).member;
}
double parameterField(const Feature& feature,const QString& field) {
    return parameterFieldRef(feature,field);
}
void updateParameters(Assembly& a) {checkOrUpdate(a,&a);}
void validateParameters(const Assembly& a) {checkOrUpdate(a,nullptr);}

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
