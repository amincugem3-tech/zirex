#include "adapters/Parameters.h"
#include "adapters/Pattern.h"
#include <QFile>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace zx;
void check(bool valid,const char* why) {
    if(!valid)throw std::runtime_error(why);
}
void near(double value,double target) {
    if(!(std::abs(value-target)<1.e-7))
        throw std::runtime_error(std::to_string(value)+" differs from "+std::to_string(target));
}
template<class Fn>void reject(Fn fn) {
    try{fn();}
    catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid parameter edit succeeded.");
}

void expressions() {
    Assembly a;
    // Forward references, case sensitivity, repeated variables and signs.
    a.parameters={{"out",0,"_x2 + X * -(-x) / 2 - 3 - 1"},
                  {"_x2",0,"(X + x) * 2 + 1.25E+1 / 5 / 2"},
                  {"X",0,"-(-.5 + 2e-2) * +10"},{"x",5,{}}};
    updateParameters(a);
    near(a.parameters[2].value,4.8);
    near(a.parameters[1].value,20.85);
    near(a.parameters[0].value,28.85);
    validateParameters(a);
    a.parameters.front().value+=1;
    reject([&]{validateParameters(a);});
    for(auto invalid:{"x + missing","out", "x * * 2","x()", "x(3)", "(x)2", "(2+3",
                      "x +",")", "x x","()","  ",".","1..3","1e+","1e9999","1e200 * 1e200",
                      "3 / (x - 5)","1e-14/1e-14","6^2","x,2","sqrt(9)","1;2","x = 0"}){
        a.parameters[0].expression=invalid;
        reject([&]{updateParameters(a);});
    }
    a.parameters[0].expression=QString(159,'-')+"1";
    updateParameters(a);
    near(a.parameters[0].value,-1);
    a.parameters[0].expression.append(" ");
    reject([&]{updateParameters(a);});
    a.parameters[0].expression="_x2";
    a.parameters[2].expression="out";
    reject([&]{updateParameters(a);});

    a.parameters={{"a",2,{}},{"b",3,{}}};
    for(QString invalid:{"","2bad","a","a b","a.b","-test","å","abcdefghijklmnopqrstuvwxyz1234567"}){
        a.parameters.back().name=invalid;
        reject([&]{updateParameters(a);});
    }
    a.parameters.back().name=QString(32,'x');
    updateParameters(a);
    for(double number:{std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity(),-1000001.}){
        a.parameters[0].value=number;
        reject([&]{updateParameters(a);});
    }

    a.parameters.clear();
    for(int i=0;i<64;++i){
        auto next=QString("p%1").arg(i+1);
        a.parameters.push_back({QString("p%1").arg(i),1,i==63?QString{}:"("+next+" + "+next+")/2 + 1"});
    }
    updateParameters(a);
    near(a.parameters[0].value,64);
    a.parameters.push_back({"extra",1,{}});
    reject([&]{updateParameters(a);});
}

void fields() {
    for(int i=0;i<kinds().size();++i){
        Assembly a;
        auto kind=Kind(i);
        a.parts.push_back(preset(kind));
        auto& c=a.parts[0];
        for(auto name:parameterFields(kind))c.bindings.push_back({name,QString::number(c.bindings.size()+1)});
        updateParameters(a);
        for(size_t j=0;j<c.bindings.size();++j)near(parameterField(c.shape,c.bindings[j].field),j+1);
        check(c.bindings.empty()==(kind==Kind::Step||kind==Kind::Lathe),"Unexpected bindable dimensions.");
        for(auto field:{"sweep","twist","count","webHoles","offset","points","constraints","density"})
            reject([&]{parameterField(c.shape,field);});
    }
    Assembly a;
    a.parts={preset(Kind::Plate),preset(Kind::Loft)};
    a.parameters={{"thickness",0,"5 * 2"}};
    a.parts[0].bindings={{"length","100"},{"height","thickness"}};
    auto fail=[&]{
        reject([&]{updateParameters(a);});
        near(a.parameters[0].value,0);
        near(a.parts[0].shape.length,80);
    };
    for(auto link:std::vector<Binding>{{"height","-1"},{"width","10001"},{"wall",""},
                                       {"fillet","4"},{"shiftX","unknown"},{"shiftX","1/0"}}){
        a.parts.back().bindings={link};
        fail();
    }
    a.parts.back().bindings={{"shiftY","1"},{"shiftY","2"}};
    fail();
    a.parts.back().bindings={{"shiftY","-thickness"}};
    updateParameters(a);
    near(a.parts[1].shape.shiftY,-10);
    near(a.parts[0].shape.length,100);
    check(&parameterFieldRef(a.parts[0].shape,"height")==&a.parts[0].shape.height,"Lost field reference.");
    auto p=patterned(a,0,Pattern{});
    p.parameters[0].expression="12";
    updateParameters(p);
    near(p.parts[2].shape.height,12);
    near(a.parts[0].shape.height,10);
}

void assembly() {
    auto a=parametersDemo();
    auto before=rebuild(a);
    near(inspectPair(*before.world[0],*before.world[1]).distance,.15);
    a.parameters[0].value=28;
    a.parameters[1].value=.3;
    a.parameters[2].value=40;
    reject([&]{rebuild(a,&before);});
    updateParameters(a);
    auto after=rebuild(a,&before);
    check(after.mass>before.mass,"Increasing the diameter and span didn't increase mass.");
    check(after.local[3]==before.local[3],"Unchanged bolt geometry was rebuilt.");
    near(after.poses[3].origin.x,39);
    near(after.poses[2].origin.z,40);
    near(inspectPair(*after.world[0],*after.world[1]).distance,.3);
    near(a.parts[2].shape.bore,28.6);
    auto bad=a;
    bad.parameters[1].value=20;
    updateParameters(bad);
    reject([&]{rebuild(bad,&after);}); // valid arithmetic, bore outside the stock

    QTemporaryDir tmp;
    check(tmp.isValid(),"No temporary directory.");
    const auto path=tmp.filePath("linked.zasm");
    saveAssembly(a,path);
    auto restored=loadAssembly(path);
    check(restored.parameters==a.parameters,"Lost named parameters.");
    for(size_t i=0;i<a.parts.size();++i)
        check(restored.parts.at(i).bindings==a.parts[i].bindings,"Lost dimension bindings.");
    near(rebuild(restored,&after).mass,after.mass);
    restored.parts[0].shape.length=42;
    reject([&]{rebuild(restored,&after);});
    reject([&]{saveAssembly(restored,path);});
    near(loadAssembly(path).parts[0].shape.length,28);

    const auto target=tmp.filePath("configured.zasm");
    const auto settings=assemblyCli({"configure",path,"shaft_d","26","clearance","0.1",target});
    near(settings["parameters"].toArray().at(3).toObject()["value"].toDouble(),26.2);
    near(loadAssembly(target).parts[1].shape.bore,26.2);
    near(loadAssembly(path).parts[1].shape.bore,28.6);
    reject([&]{assemblyCli({"configure",path,"shaft_d","18",target});});
    const auto invalid=tmp.filePath("invalid.zasm");
    reject([&]{assemblyCli({"configure",path,"bore_d","22",invalid});});
    reject([&]{assemblyCli({"configure",path,"shaft_d","22","shaft_d","26",invalid});});
    reject([&]{assemblyCli({"configure",path,"shaft_d","nan",invalid});});
    reject([&]{assemblyCli({"configure",path,"clearance","18",invalid});});
    check(!QFile::exists(invalid),"An invalid CLI edit published a file.");

    QFile file(path);
    check(file.open(QIODevice::ReadOnly),"Cannot read assembly.");
    auto obj=QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    check(obj["schema"].toString()=="zirex.assembly/2","Wrong parameterized assembly schema.");
    auto rows=obj["parameters"].toArray();
    auto row=rows.at(0).toObject();
    row["value"]=35;
    rows[0]=row;
    obj["parameters"]=rows;
    check(file.open(QIODevice::WriteOnly),"Cannot write stale assembly.");
    check(file.write(QJsonDocument(obj).toJson())>0,"Cannot save stale assembly.");
    file.close();
    reject([&]{loadAssembly(path);});
}
} // namespace

int main() {
    try {
        expressions();fields();assembly();
        std::cout<<"Dimension equation checks passed.\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
