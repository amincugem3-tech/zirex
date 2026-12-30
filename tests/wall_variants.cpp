#include "adapters/WallVariants.h"
#include "adapters/HousingDemo.h"
#include "adapters/Parameters.h"
#include "adapters/Wall.h"
#include <source_location>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using namespace zx;
void check(bool valid,const char* why){
    if(!valid)throw std::runtime_error(why);
}
void near(double observed,double expected,double tolerance=1.e-6){
    check(std::abs(observed-expected)<=tolerance,"Unexpected wall study value.");
}
template<class F> void reject(F operation,std::source_location where=std::source_location::current()){
    try{operation();}
    catch(const std::runtime_error&){return;}
    throw std::runtime_error("Invalid wall study request accepted at line "+std::to_string(where.line()));
}
void housing(){
    const auto a=housingDemo();
    const auto initial=parameterRows(a);
    const auto result=wallVariants(a,1,3,7,"wall",{2,0,3.5,2});
    const auto rows=result["rows"].toArray();
    check(rows.size()==4&&result["complete"]==false&&result["failed"]==1&&result["succeeded"]==3,
          "Incorrect summary of partially valid candidates.");
    const auto original=rows[0].toObject(),bad=rows[1].toObject(),improved=rows[2].toObject();
    check(original==rows[3].toObject()&&original["ok"]==true&&improved["ok"]==true,
          "A subsequent calculation reused another candidate's dimensions.");
    check(bad["ok"]==false&&bad["value"]==0&&!bad["error"].toString().isEmpty()
          &&!bad.contains("assemblyMassG")&&!bad.contains("thinMm2"),"Failed row leaked metrics.");
    check(original["thinMm2"].toDouble()>0&&improved["thinMm2"]==0&&improved["unresolvedMm2"].toDouble()>0,
          "Unexpected thin area on the flanged housing.");
    near(original["minMm"].toDouble(),2,.01);
    near(improved["minMm"].toDouble(),3.5,.01);
    check(improved["assemblyMassG"].toDouble()>original["assemblyMassG"].toDouble(),
          "Increasing the wall should add material.");
    const auto selected=wallCandidate(a,"wall",3.5);
    near(selected.parts[0].shape.points[11].x,27.5);
    near(selected.parts[0].shape.points[12].x,27.5);
    const auto build=rebuild(selected);
    near(improved["assemblyMassG"].toDouble(),build.mass);
    auto expected=wallReport(analyzeWall(*build.world[0],3,7),1,selected.parts[0].name,false);
    for(auto it=expected.begin();it!=expected.end();++it)
        check(improved[it.key()]==it.value(),"Candidate statistics do not match an independent analysis.");
    check(parameterRows(a)==initial&&a.parts[0].shape.points[11].x==26,"Changed the base assembly.");
    reject([&]{wallCandidate(a,"wall",0);});
}
void otherDesign(){
    auto a=parametersDemo();
    auto result=wallVariants(a,2,2,10,"shaft_d",{26,30});
    check(result["complete"]==true&&result["succeeded"]==2,"A second design family failed.");
    auto b=wallCandidate(a,"shaft_d",30);
    near(b.parts[1].shape.bore,30.3);
    const auto metrics=result["rows"].toArray().at(1).toObject();
    check(metrics["id"]==2&&!metrics.contains("faces"),"Wrong component or unrequested face detail.");
    near(metrics["assemblyMassG"].toDouble(),rebuild(b).mass);
    near(a.parts[1].shape.bore,24.3);
    for(QString name:{"missing","bore_d"}){
        reject([&]{wallVariants(a,2,2,10,name,{26});});
        reject([&]{wallCandidate(a,name,26);});
    }
    for(int id:{0,int(a.parts.size())+1})reject([&]{wallVariants(a,id,2,10,"shaft_d",{26});});
    const auto nan=std::numeric_limits<double>::quiet_NaN();
    for(double limit:{nan,-1.,0.,10.,11.})reject([&]{wallVariants(a,2,limit,10,"shaft_d",{26});});
    reject([&]{wallVariants(a,2,2,100001,"shaft_d",{26});});
    reject([&]{wallVariants(a,2,2,10,"shaft_d",{});});
    reject([&]{wallVariants(a,2,2,10,"shaft_d",std::vector<double>(10,26));});
    reject([&]{wallVariants(a,2,2,10,"shaft_d",{26,nan});});
    reject([&]{wallCandidate(a,"shaft_d",nan);});
    a.parts[0].density=-1;
    reject([&]{wallVariants(a,2,2,10,"shaft_d",{26});});
    reject([&]{wallCandidate(a,"shaft_d",26);});
}
}

int main(){
    try{
        housing();
        otherDesign();
        std::cout<<"Wall studies, partial failures and independent candidate selection passed.\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
