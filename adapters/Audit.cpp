#include "Audit.h"
#include "GuardEngine.h"
#include "Guard.h"
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace zx {
namespace {
constexpr double infinity=std::numeric_limits<double>::infinity();
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
QJsonValue timeOrNull(double t){return std::isfinite(t)?QJsonValue(t):QJsonValue(QJsonValue::Null);}
QJsonArray ids(const std::vector<int>& group){
    QJsonArray rows;
    for(int id:group)rows.append(id);
    return rows;
}

using Pair=std::pair<int,int>;
std::vector<Pair> selectPairs(const Assembly& a,const Sequence& seq,const AuditOptions& opt){
    const int n=int(a.parts.size());
    const bool cross=opt.scope=="cross";
    require(cross||opt.scope=="moving"||opt.scope=="all","Use moving, all or cross.");
    if(cross)require(!opt.groupA.empty()&&!opt.groupB.empty(),"Choose two nonempty part groups.");
    else require(opt.groupA.empty()&&opt.groupB.empty(),"Groups are only valid for a cross audit.");
    std::vector<int> groups(n);
    auto assign=[&](const std::vector<int>& group,int label){
        for(int id:group){
            require(id>=1&&id<=n,"Choose existing component IDs.");
            require(!groups[id-1],"Groups must be disjoint and cannot contain duplicates.");
            groups[id-1]=label;
        }
    };
    assign(opt.groupA,1);assign(opt.groupB,2);

    // Each bit denotes a varying joint in the part's ancestor chain.
    std::vector<unsigned> drivers(n);
    for(size_t k=0;k<seq.tracks.size();++k){
        const auto& t=seq.tracks[k];
        if(std::any_of(t.keys.begin(),t.keys.end(),[&](MotionKey p){return p.value!=t.keys.front().value;}))
            drivers[t.joint]=1u<<k;
    }
    for(int i=0;i<n;++i)if(a.parts[i].parent>=0)drivers[i]|=drivers[a.parts[i].parent];
    std::vector<Pair> pairs;
    for(int i=0;i<n;++i)for(int j=i+1;j<n;++j){
        if(cross&&groups[i]*groups[j]!=2)continue;
        if(opt.scope=="moving"&&drivers[i]==drivers[j])continue;
        pairs.emplace_back(i+1,j+1);
    }
    return pairs;
}

struct Cancelled : std::runtime_error {
    Cancelled():std::runtime_error("Motion audit cancelled."){}
};

QJsonObject evaluate(const detail::GuardEngine& engine,int a,int b,const AuditOptions& opt,
                     int& checks,bool& exhausted,const std::function<void()>& poll){
    QJsonObject row{{"a",a},{"b",b},{"status","Unresolved"},{"checks",0},{"resolved",false},
        {"possibleFrom",0.},{"firstHit",QJsonValue::Null},{"bracketMs",QJsonValue::Null},
        {"lowerBoundMm",0.},{"state",""},{"gapMm",QJsonValue::Null},{"overlapMm3",QJsonValue::Null},
        {"method","Bounds"}};
    const int before=checks;
    try{
        const double lower=engine.boxFloor(a,b);
        if(lower>std::max(1.e-6,opt.clearanceMm+1.e-9)){
            row["status"]="Clear";row["resolved"]=true;
            row["possibleFrom"]=QJsonValue::Null;row["lowerBoundMm"]=lower;
            return row;
        }
        const int remaining=std::min(opt.budget-checks,opt.pairBudget);
        if(!remaining){
            exhausted=true;
            row["method"]="Skipped";
            return row;
        }
        row["method"]="Guard";
        const auto guard=engine.run(a,b,opt.clearanceMm,opt.toleranceMs,remaining,[&]{
            poll();
            // Count failed measurement attempts against the global budget too.
            ++checks;
        });
        exhausted|=guard["exhausted"].toBool();
        for(const auto key:{"status","resolved","possibleFrom","firstHit","bracketMs","lowerBoundMm"})
            row[key]=guard[key];
        if(row["firstHit"].isDouble()){
            for(const auto item:guard["probes"].toArray()){
                const auto p=item.toObject();
                if(p["time"]!=row["firstHit"])continue;
                for(const auto key:{"state","gapMm","overlapMm3"})row[key]=p[key];
                break;
            }
        }
    }catch(const Cancelled&){throw;}
    catch(const std::runtime_error& e){
        row["status"]="Error";row["error"]=QString::fromUtf8(e.what()).left(240);
    }
    row["checks"]=checks-before;
    return row;
}
}

QJsonObject motionAudit(const Assembly& a,const Sequence& seq,const AuditOptions& opt,AuditProgress progress){
    require(opt.clearanceMm>=0&&opt.clearanceMm<=1000,"Choose a clearance between 0 and 1000 mm.");
    require(opt.toleranceMs>=.01&&opt.toleranceMs<=100,"Choose a tolerance between 0.01 and 100 ms.");
    require(opt.pairBudget>=8&&opt.pairBudget<=4096,"Choose 8 to 4096 measurements per pair.");
    require(opt.budget>=8&&opt.budget<=100000,"Choose 8 to 100000 measurements in total.");
    const detail::GuardEngine engine(a,seq);
    const auto pairs=selectPairs(a,seq,opt);
    const int n=int(a.parts.size()),total=n*(n-1)/2,selected=int(pairs.size());
    int checks=0,clear=0,unresolved=0,errors=0,violations=0,culled=0,skipped=0,unfinished=0;
    int firstA=0,firstB=0;
    double hit=infinity,possible=infinity;
    bool exhausted=false;
    QJsonArray parts,rows;
    for(int i=0;i<n;++i)parts.append(QJsonObject{{"id",i+1},{"name",a.parts[i].name}});
    auto poll=[&]{if(progress&&!progress(int(rows.size()),selected))throw Cancelled();};
    for(auto [u,v]:pairs){
        poll();
        const auto row=evaluate(engine,u,v,opt,checks,exhausted,poll);
        const auto status=row["status"].toString();
        if(status=="Violation")++violations;
        else if(status=="Clear")++clear;
        else if(status=="Error")++errors;
        else ++unresolved;
        if(!row["resolved"].toBool())++unfinished;
        if(status=="Clear"&&row["method"]=="Bounds")++culled;
        if(row["method"]=="Skipped")++skipped;
        const double t=row["firstHit"].toDouble(infinity);
        if(t<hit){hit=t;firstA=u;firstB=v;}
        possible=std::min(possible,row["possibleFrom"].toDouble(infinity));
        rows.append(row);
    }
    poll();
    // An unseen pair could violate the threshold as early as t=0. Never
    // present the earliest measured witness as an exact global answer.
    const bool found=std::isfinite(hit),allClear=selected>0&&clear==selected;
    const double width=found?(hit-possible)*1000:infinity;
    return {{"schema","zerix.audit/1"},{"scope",opt.scope},{"groupA",ids(opt.groupA)},{"groupB",ids(opt.groupB)},
        {"clearanceMm",opt.clearanceMm},{"toleranceMs",opt.toleranceMs},{"pairBudget",opt.pairBudget},
        {"budget",opt.budget},{"seconds",seq.seconds},{"parts",parts},{"totalPairs",total},{"selected",selected},
        {"excluded",total-selected},{"skipped",skipped},{"checks",checks},{"culled",culled},{"clear",clear},
        {"violations",violations},{"unresolved",unresolved},{"errors",errors},{"unfinished",unfinished},
        {"exhausted",exhausted},{"complete",selected>0&&!unfinished},{"resolved",allClear||width<=opt.toleranceMs},
        {"status",found?"Violation":allClear?"Clear":"Unresolved"},
        {"firstA",found?QJsonValue(firstA):QJsonValue(QJsonValue::Null)},
        {"firstB",found?QJsonValue(firstB):QJsonValue(QJsonValue::Null)},
        {"possibleFrom",timeOrNull(possible)},{"firstHit",timeOrNull(hit)},{"bracketMs",timeOrNull(width)},
        {"rows",rows},{"warning",selected?
         "Rigid piecewise-linear joint motion. First pair identifies a measured witness only. Check scope, resolved and complete.":
         "No pairs selected. Try all pairs or check the motion tracks."}};
}

void saveAudit(const QJsonObject& report,const QString& path){saveGuard(report,path);}

QJsonObject auditCli(const QStringList& args){
    require(args.size()==8||args.size()==9,
            "Use assembly audit FILE CLIP|default moving|all|1,2:3,4 CLEARANCE_MM TOLERANCE_MS PAIR_BUDGET BUDGET [NEW.json].");
    if(args.size()==9)require(!QFileInfo::exists(args[8])&&!QFileInfo(args[8]).isSymLink(),"Use a new report file.");
    AuditOptions o;
    const auto groups=args[3].split(':');
    if(groups.size()==2){
        o.scope="cross";
        for(const auto& item:groups[0].split(','))o.groupA.push_back(item.toInt());
        for(const auto& item:groups[1].split(','))o.groupB.push_back(item.toInt());
    }else{
        require(args[3]=="moving"||args[3]=="all","Use moving, all, or two groups like 1,2:3,4.");
        o.scope=args[3];
    }
    bool ok=false;
    o.clearanceMm=args[4].toDouble(&ok);
    require(ok,"Enter a numeric clearance in mm.");
    o.toleranceMs=args[5].toDouble();o.pairBudget=args[6].toInt();o.budget=args[7].toInt();
    const auto model=loadAssembly(args[1]);
    const auto clip=args[2]=="default"?defaultSequence(model):loadSequence(model,args[2]);
    auto result=motionAudit(model,clip,o);
    if(args.size()==9){saveAudit(result,args[8]);result["output"]=args[8];}
    return result;
}
}
