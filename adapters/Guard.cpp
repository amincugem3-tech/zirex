#include "Guard.h"
#include "GuardEngine.h"
#include "Clash.h"
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <set>
#include <stdexcept>

namespace zx {
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
struct Driver {const MotionTrack* track; int part;};
struct Probe {
    Contact measure;
    QString state;
    std::vector<double> radii;
    std::vector<std::array<double,3>> axes;
    std::array<double,3> separation;
};
bool ancestor(const Assembly& model,int joint,int part){
    for(int i=part;i>=0;i=model.parts[i].parent)if(i==joint)return true;
    return false;
}
double radiusBound(const Geometry& g,Vec pivot){
    auto extent=[](double x,double lo,double hi){return std::max(std::abs(x-lo),std::abs(x-hi));};
    return std::hypot(extent(pivot.x,g.low.x,g.high.x),extent(pivot.y,g.low.y,g.high.y),
                      extent(pivot.z,g.low.z,g.high.z))+2.e-6;
}
constexpr double infinity=std::numeric_limits<double>::infinity();
QJsonValue timeOrNull(double t){return std::isfinite(t)?QJsonValue(t):QJsonValue(QJsonValue::Null);}

std::vector<Driver> relativeDrivers(const Assembly& model,const Sequence& seq,int a,int b){
    std::vector<Driver> drivers;
    for(const auto& track:seq.tracks){
        const bool left=ancestor(model,track.joint,a-1),right=ancestor(model,track.joint,b-1);
        // Common ancestors rigidly transform both solids. They cancel in the distance.
        if(left==right)continue;
        drivers.push_back({&track,left?a-1:b-1});
    }

    return drivers;
}

Probe reference(const Assembly& model,const Build& build,int a,int b,
                const std::vector<Driver>& drivers,Contact m){
    const auto& g=*build.world[a-1];
    const auto& h=*build.world[b-1];
    auto gap=[](double x,double y,double u,double v){return std::max(x-v,u-y);};
    Probe probe{m,pairState(m),{},{},{
        gap(g.low.x,g.high.x,h.low.x,h.high.x),
        gap(g.low.y,g.high.y,h.low.y,h.high.y),
        gap(g.low.z,g.high.z,h.low.z,h.high.z)}};
    for(const auto& driver:drivers){
        const auto& c=model.parts[driver.track->joint];
        const auto& rotation=build.poses[c.parent].rotation;
        const int column=c.axis=="X"?0:c.axis=="Y"?1:2;
        probe.axes.push_back({rotation[column],rotation[column+3],rotation[column+6]});
        double radius=0;
        if(c.mate==4){
            auto pivot=worldAnchor(model,build,c.parent,c.target,c.hole,c.offset);
            radius=radiusBound(*build.world[driver.part],pivot);
            require(std::isfinite(radius),"The joint sweep radius could not be bounded.");
        }
        probe.radii.push_back(radius);
    }
    return probe;
}

// Each span lies within one linear piece of every relevant track. From
// the reference pose, replace joint values in root-to-leaf order. Earlier
// changes transform the pivot and body rigidly together, so each turn is
// bounded by its reference radius. Sum the displacements on both chains.
template<class Excursion>
double displacementFloor(const Assembly& model,const std::vector<Driver>& drivers,
                         const Probe& p,Excursion excursion){
    double movement=0;
    auto axial=p.separation;
    for(size_t k=0;k<drivers.size();++k){
        const auto& t=*drivers[k].track;
        const double d=excursion(t);
        if(d==0)continue;
        const auto& axis=p.axes[k];
        // If all active turns are about a given world axis, they preserve
        // projection onto it, including projections of descendant sliders.
        // Any non-parallel turn disables this extra bound on that axis.
        if(model.parts[t.joint].mate==5){
            movement+=d;
            for(int j=0;j<3;++j)axial[j]-=d*std::abs(axis[j]);
        }else{
            movement+=2*p.radii[k]*std::sin(std::min(180.,d)*std::numbers::pi/360.);
            for(int j=0;j<3;++j)
                if(axis[(j+1)%3]!=0||axis[(j+2)%3]!=0)axial[j]=-infinity;
        }
    }
    const double axisBound=std::min(p.measure.distance,*std::max_element(axial.begin(),axial.end()));
    return std::max(p.measure.distance-movement,axisBound)-movement*1.e-12-2.e-6;
}
}

detail::GuardEngine::GuardEngine(const Assembly& a,const Sequence& clip)
    : model(a),seq(clip),initial(rebuild(sequencePose(a,clip,0))) {}

double detail::GuardEngine::boxFloor(int a,int b) const{
    const auto drivers=relativeDrivers(model,seq,a,b);
    Contact m;
    m.distance=solidBoxGap(*initial.world[a-1],*initial.world[b-1]);
    const auto p=reference(model,initial,a,b,drivers,m);
    return displacementFloor(model,drivers,p,[](const MotionTrack& t){
        double delta=0;
        for(const auto& k:t.keys)delta=std::max(delta,std::abs(k.value-t.keys.front().value));
        return delta;
    });
}

QJsonObject motionGuard(const Assembly& model,const Sequence& seq,int a,int b,double clearance,
                        double toleranceMs,int budget){
    require(budget>=8&&budget<=4096,"Choose a budget of 8 to 4096 measurements.");
    return detail::GuardEngine(model,seq).run(a,b,clearance,toleranceMs,budget);
}

QJsonObject detail::GuardEngine::run(int a,int b,double clearance,double toleranceMs,int budget,
                                     const std::function<void()>& beforeProbe) const{
    require(a>=1&&b>=1&&a<=int(model.parts.size())&&b<=int(model.parts.size())&&a!=b,
            "Choose two different existing component IDs.");
    require(clearance>=0&&clearance<=1000,"Choose a clearance from 0 to 1000 mm.");
    require(toleranceMs>=.01&&toleranceMs<=100,"Choose a time tolerance from 0.01 to 100 ms.");
    require(budget>0&&budget<=4096,"No measurements available.");
    const double limit=std::max(1.e-6,clearance+1.e-9);
    const auto drivers=relativeDrivers(model,seq,a,b);
    std::set<double> knots{0,seq.seconds};
    for(const auto& driver:drivers)
        for(const auto& key:driver.track->keys)knots.insert(key.time);
    std::map<double,Probe> probes;
    double hit=infinity;
    auto sample=[&](double time)->const Probe*{
        if(auto it=probes.find(time);it!=probes.end())return &it->second;
        if(int(probes.size())>=budget)return nullptr;
        if(beforeProbe)beforeProbe();
        const auto build=time==0 ? initial : rebuild(sequencePose(model,seq,time),&initial);
        const auto m=inspectPair(*build.world[a-1],*build.world[b-1]);
        require(std::isfinite(m.distance)&&m.distance>=0&&std::isfinite(m.volume)&&m.volume>=0,
                "Invalid solid measurement. No clearance conclusion is available.");
        auto probe=reference(model,build,a,b,drivers,m);
        if(probe.state=="Clearance")probe.state=m.distance<=limit?"Near":"Clear";
        if(probe.state!="Clear")hit=std::min(hit,time);
        return &probes.emplace(time,std::move(probe)).first->second;
    };
    auto bound=[&](const Probe& p,double time,double start,double end){
        return displacementFloor(model,drivers,p,[&](const MotionTrack& t){
            const double v=trackValue(t,time);
            return std::max(std::abs(trackValue(t,start)-v),std::abs(trackValue(t,end)-v));
        });
    };

    std::map<double,double> pending;
    for(auto it=knots.begin();std::next(it)!=knots.end();++it)pending.emplace(*it,*std::next(it));
    double lower=infinity,uncertain=infinity;
    int cleared=0,splits=0;
    bool exhausted=false;
    sample(0);
    while(!pending.empty()){
        const double possible=std::min(uncertain,pending.begin()->first);
        if((hit-possible)*1000<=toleranceMs)break;
        // Prefer earlier spans, but keep probing wider neighbours if the
        // earliest interval is grazing the threshold at numerical precision.
        auto next=pending.end();
        double priority=infinity;
        for(auto it=pending.begin();it!=pending.end()&&it->first<hit;++it){
            const auto [start,end]=*it;
            const double score=start-(end-start);
            if(score<priority){priority=score;next=it;}
        }
        if(next==pending.end())break;
        const auto [start,end]=*next;
        const auto left=sample(start);
        if(!left){exhausted=true;break;}
        if(hit<=start){pending.erase(next);continue;}
        double floor=bound(*left,start,start,end);
        if(floor<=limit&&std::none_of(drivers.begin(),drivers.end(),[&](const Driver& d){
            return trackValue(*d.track,start)!=trackValue(*d.track,end);
        })){
            // More probes of an identical pose cannot resolve a numerical margin.
            uncertain=std::min(uncertain,start);pending.erase(next);continue;
        }
        if(floor<=limit){
            const auto right=sample(end);
            if(!right){exhausted=true;break;}
            floor=std::max(floor,bound(*right,end,start,end));
        }
        const double mid=std::midpoint(start,end);
        if(floor<=limit){
            const auto center=sample(mid);
            if(!center){exhausted=true;break;}
            floor=std::max(floor,bound(*center,mid,start,end));
        }
        pending.erase(next);
        if(floor>limit&&hit>end){
            lower=std::min(lower,floor);++cleared;
        }else if(mid<=start||mid>=end){
            uncertain=std::min(uncertain,start);
        }else{
            ++splits;
            pending.emplace(start,mid);
            if(mid<hit)pending.emplace(mid,end);
        }
    }
    const double possible=std::min({uncertain,hit,pending.empty()?infinity:pending.begin()->first});
    const bool found=std::isfinite(hit),clear=!std::isfinite(possible);
    const double width=found?(hit-possible)*1000:infinity;
    QJsonArray rows;
    for(const auto& [time,p]:probes){
        rows.append(QJsonObject{{"time",time},{"state",p.state},{"gapMm",p.measure.distance},
                                {"overlapMm3",p.measure.volume}});
    }
    return {{"schema","zerix.guard/1"},{"a",a},{"b",b},{"nameA",model.parts[a-1].name},{"nameB",model.parts[b-1].name},
            {"clearanceMm",clearance},{"seconds",seq.seconds},{"budget",budget},{"toleranceMs",toleranceMs},
            {"segments",int(knots.size())-1},{"checks",int(probes.size())},{"splits",splits},{"cleared",cleared},
            {"status",found?"Violation":clear?"Clear":"Unresolved"},{"exhausted",exhausted},
            {"resolved",clear||width<=toleranceMs},{"possibleFrom",timeOrNull(possible)},{"firstHit",timeOrNull(hit)},
            {"bracketMs",timeOrNull(width)},{"lowerBoundMm",clear?lower:0.},{"probes",rows},
            {"warning","One pair only. Rigid, piecewise-linear joint motion and numerical solid distances. "
                       "A hit is a measured threshold breach. An unresolved interval cannot establish clearance."}};
}

void saveGuard(const QJsonObject& report,const QString& path){
    require(QFileInfo(path).suffix().toLower()=="json","Use a new .json report.");
    QSaveFile file(path);
    auto bytes=QJsonDocument(report).toJson();
    require(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size()&&file.commit(),
            "Cannot save the clearance report.");
}
QJsonObject guardCli(const QStringList& args){
    require(args.size()==8||args.size()==9,
            "Use assembly guard MODEL.zasm CLIP.zmotion|default A B CLEARANCE_MM TOLERANCE_MS BUDGET [REPORT.json].");
    if(args.size()==9)require(!QFileInfo::exists(args[8])&&!QFileInfo(args[8]).isSymLink(),"Use a new report file.");
    bool ok=false;
    double threshold=args[5].toDouble(&ok);
    require(ok,"Enter a numeric clearance in mm.");
    const auto model=loadAssembly(args[1]);
    const auto clip=args[2]=="default"?defaultSequence(model):loadSequence(model,args[2]);
    auto result=motionGuard(model,clip,args[3].toInt(),args[4].toInt(),threshold,args[6].toDouble(),args[7].toInt());
    if(args.size()==9){saveGuard(result,args[8]);result["output"]=args[8];}
    return result;
}
}
