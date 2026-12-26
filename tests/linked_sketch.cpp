#include "adapters/Parameters.h"
#include "adapters/Pattern.h"
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
using namespace zx;
constexpr double pi=std::numbers::pi_v<double>;
void check(bool valid,const char* why){
    if(!valid)throw std::runtime_error(why);
}
void near(double actual,double expected){
    if(!(std::abs(actual-expected)<1.e-7*std::max(1.,std::abs(expected))))
        throw std::runtime_error(std::to_string(actual)+" differs from "+std::to_string(expected));
}
template<class Fn>void reject(Fn fn){
    try{fn();}
    catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid linked design was accepted.");
}

void simultaneous(){
    auto a=bracketDemo();
    auto& bracket=a.parts.at(0);
    auto& f=bracket.shape;
    // The width appears both as a signed horizontal offset and a length.
    // Either update alone conflicts with the other constraint.
    f.constraints.push_back({Rule::Length,0,1,60});
    reject([&]{driveDimension(f,2,80);});
    a.parameters={{"span",80,{}},{"web",0,"span / 8"}};
    bracket.bindings={{"constraint.3","span"},{"constraint.13","span"},
                      {"constraint.5","web"},{"constraint.6","web"}};
    const auto fields=parameterFields(f);
    check(fields.contains("constraint.13")&&fields.contains("constraint.3"),"Missing dimensions.");
    for(QString key:{"constraint.7","constraint.8","constraint.0","constraint.03","constraint.14"}){
        check(!fields.contains(key),"Invalid field in sketch catalog.");
        reject([&]{parameterField(f,key);});
        auto bad=a;
        bad.parts[0].bindings.push_back({key,"0"});
        reject([&]{updateParameters(bad);});
    }
    updateParameters(a);
    near(f.points[1].x,80);
    near(f.points[2].x,80);
    near(parameterField(f,"constraint.13"),80);
    near(rebuild(a).local[0]->volume,27500);
    auto solved=solveSketch(f.points,f.constraints);
    check(!solved.dof&&solved.redundant==1,"Unexpected rank for linked bracket.");

    // A failure in a later part must leave all previously solved geometry
    // and derived values untouched, including the first part's points.
    a.parts.push_back(bracket);
    a.parts[1].bindings[1].expression="span - 1";
    a.parameters[0].value=96;
    reject([&]{updateParameters(a);});
    near(a.parameters[1].value,10);
    for(const auto& part:a.parts){
        near(part.shape.points[1].x,80);
        near(part.shape.constraints[2].value,80);
    }
    a.parts[1].bindings[1].expression="span";
    a.parameters[0].expression="web + 2";
    reject([&]{updateParameters(a);});
    near(a.parts[0].shape.points[1].x,80);
}

void lathe(){
    auto a=bearingDemo();
    a.parts.resize(1); // isolate the revolved outer race
    auto& c=a.parts[0];
    a.parameters={{"radius",58,{}},{"relief",3,{}}};
    c.bindings={{"constraint.3","radius"},{"constraint.4","radius - relief"}};
    updateParameters(a);
    check(c.shape.kind==Kind::Lathe&&hasLinkedConstraints(c),"Missing lathe links.");
    for(int i:{1,2,5,6})near(c.shape.points[i].x,58);
    for(int i:{3,4})near(c.shape.points[i].x,55);
    near(c.shape.sweep,276);
    // Two 6 mm shoulders and the 12 mm recessed band sweep 276 degrees.
    near(rebuild(a).local[0]->volume,pi*12*((58*58-43*43)+(55*55-43*43))*276/360);
    reject([&]{parameterField(c.shape,"constraint.8");});
    reject([&]{parameterField(c.shape,"sweep");});
}

void history(){
    auto source=machiningDemo();
    check(source.parts.size()==5&&source.parts[0].shape.cuts.size()==6,"Incomplete machining fixture.");
    auto before=rebuild(source);
    auto& cuts=source.parts[0].shape.cuts;
    // Reverse the row numbers of the holes without changing their identities.
    std::reverse(cuts.begin()+2,cuts.end());
    auto reordered=rebuild(source,&before);
    near(reordered.mass,before.mass);
    Pattern grid;grid.dx=190;
    auto a=patterned(source,0,grid,reordered);
    check(a.parts.size()==10,"Pattern failed to carry attached fasteners.");
    for(auto& parameter:a.parameters){
        if(parameter.name=="span")parameter.value=144;
        if(parameter.name=="breadth")parameter.value=84;
        if(parameter.name=="stock")parameter.value=20;
        if(parameter.name=="drill")parameter.value=9;
        if(parameter.name=="slot_w")parameter.value=14;
    }
    updateParameters(a);
    const auto b=rebuild(a,&reordered);
    check(b.local[0]==b.local[5],"Identical patterned histories rebuilt different geometry.");
    const auto slot=(72-14)*14+pi*7*7;
    // The through slot starts inside the blind recess. Deduct its area only
    // through the remaining 15 mm. The four mounting holes miss the recess.
    const auto remaining=144*84*20-96*50*5-slot*15-4*pi*4.5*4.5*20;
    for(int id:{0,5}){
        const auto& base=a.parts[id];
        const double center=id==0?0:grid.dx;
        near(b.local[id]->volume,remaining);
        near(base.shape.points[0].x,-72);
        near(base.shape.points[2].y,42);
        near(parameterField(base.shape,"cut.guide.length"),72);
        near(parameterField(base.shape,"cut.recess.width"),50);
        auto anchor=[&](const QString& name){return worldAnchor(a,b,id,name,0,{});};
        near(anchor("CutFloor.recess").z,15);
        near(anchor("CutTop.recess").z,20);
        near(anchor("CutFloor.guide").z,0);
        reject([&]{anchor("CutTop.unknown");});
        for(int i=0;i<4;i++){
            int child=id+1+i;
            auto key="mount"+QString::number(i+1);
            const auto hole=anchor("CutTop."+key);
            const auto shoulder=worldAnchor(a,b,child,"Shoulder",0,{});
            check(a.parts[child].parent==id,"Bolt attached to the wrong patterned base.");
            near(hole.x,center+(i%2?60:-60));near(hole.y,i<2?-30:30);near(hole.z,20);
            near(shoulder.x,hole.x);near(shoulder.y,hole.y);near(shoulder.z,hole.z);
            near(b.poses[child].origin.z,-4);
            near(parameterField(base.shape,"cut."+key+".width"),9);
        }
    }
    near(source.parts[0].shape.points[0].x,-60);
    near(parameterField(source.parts[0].shape,"cut.mount1.x"),-48);
    a.parts[0].shape.cuts.back().suppressed=true;
    reject([&]{rebuild(a,&b);}); // the named mount is still in use
}

QJsonObject read(const QString& path){
    QFile file(path);
    check(file.open(QIODevice::ReadOnly),"Cannot read assembly.");
    return QJsonDocument::fromJson(file.readAll()).object();
}
void write(const QString& path,const QJsonObject& doc){
    QFile file(path);
    auto data=QJsonDocument(doc).toJson();
    check(file.open(QIODevice::WriteOnly)&&file.write(data)==data.size(),"Cannot write fixture.");
}
void persistence(){
    QTemporaryDir tmp;
    check(tmp.isValid(),"No temporary folder.");
    const auto path=tmp.filePath("linked.zasm"),tamper=tmp.filePath("invalid.zasm");
    auto roundTrip=[&](const Assembly& a,int version){
        saveAssembly(a,path);
        const auto doc=read(path);
        check(doc["schema"]=="zirex.assembly/"+QString::number(version),"Wrong on-disk assembly version.");
        auto restored=loadAssembly(path);
        check(restored.parameters==a.parameters&&restored.parts.size()==a.parts.size(),"Lost parameters or parts.");
        for(size_t i=0;i<a.parts.size();i++){
            const auto& original=a.parts[i];
            const auto& copy=restored.parts[i];
            check(original.bindings==copy.bindings&&original.shape.cuts==copy.shape.cuts&&
                  original.shape.constraints==copy.shape.constraints,"Lost feature history or bindings.");
        }
        return doc;
    };
    roundTrip(bracketDemo(),1);
    roundTrip(parametersDemo(),2);
    auto bracket=bracketDemo();
    bracket.parts[0].bindings={{"constraint.3","60"}};
    auto links=roundTrip(bracket,3);
    links["schema"]="zirex.assembly/2";
    write(tamper,links);
    reject([&]{loadAssembly(tamper);});
    auto stock=bracketDemo();
    stock.parts[0].shape.cuts={{"Mount",CutKind::Hole,20,5,4}};
    roundTrip(stock,3);
    auto a=machiningDemo();
    const auto good=roundTrip(a,3);
    const auto target=tmp.filePath("detached.zasm");
    reject([&]{assemblyCli({"dimension",path,"1","3","124",target});});
    check(!QFile::exists(target),"CLI detached a linked dimension.");

    for(int i=0;i<3;i++){
        auto stale=a;
        auto& f=stale.parts[0].shape;
        if(i==0)f.points[0].x+=1;
        if(i==1)f.constraints[2].value+=1;
        if(i==2)f.cuts[0].length+=1;
        reject([&]{saveAssembly(stale,path);});
        check(read(path)==good,"A failed save replaced the valid design.");
        auto bad=good;
        auto parts=bad["parts"].toArray();
        auto part=parts.at(0).toObject();
        auto shape=part["shape"].toObject();
        if(i==0){
            auto points=shape["points"].toArray();
            points[0]=QJsonArray{f.points[0].x,f.points[0].y};
            shape["points"]=points;
        }else if(i==1){
            auto rules=shape["constraints"].toArray();
            auto rule=rules.at(2).toObject();
            rule["value"]=f.constraints[2].value;rules[2]=rule;
            shape["constraints"]=rules;
        }else shape["cuts"]=cutRows(f);
        part["shape"]=shape;parts[0]=part;bad["parts"]=parts;
        write(tamper,bad);
        reject([&]{loadAssembly(tamper);});
    }
}
}
int main(){
    try{simultaneous();lathe();history();persistence();}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Linked sketch and machining history checks passed.\n";
}
