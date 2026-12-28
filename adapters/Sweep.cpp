#include "Sweep.h"
#include "Clash.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
constexpr int maxEvents=2000;
enum State { Interference, Error, Touch, Near, Clear };
constexpr const char* labels[]{"Interference","Error","Contact","Near"};
constexpr const char* counts[]{"interferences","errors","contacts","near"};

struct Measurement {
    State state=Clear;
    double gap=0,volume=0;
    QString error;
};
struct Event {
    int a,b;
    double first,last,worst;
    int hits;
    Measurement peak;
};
struct Pair {
    int i,j;
    unsigned relativeTracks;
    Measurement previous;
    int current=-1;
};
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}

Measurement measure(const Geometry& a,const Geometry& b,double clearance,int& checked,int& skipped){
    if(solidBoxGap(a,b)>std::max(clearance,1.e-6)+2.e-6){
        ++skipped;return {};
    }
    ++checked;
    try{
        const auto m=inspectPair(a,b);
        require(std::isfinite(m.distance)&&m.distance>=0&&std::isfinite(m.volume)&&m.volume>=0,
                "Invalid solid intersection or distance.");
        const auto state=pairState(m);
        if(state=="Interference")return {Interference,m.distance,m.volume,{}};
        if(state=="Contact")return {Touch,m.distance,m.volume,{}};
        if(m.distance<=clearance+1.e-9)return {Near,m.distance,m.volume,{}};
        return {};
    }catch(const std::runtime_error& ex){
        return {Error,0,0,QString::fromUtf8(ex.what()).left(240)};
    }
}
QJsonObject describe(const Event& event){
    const auto& m=event.peak;
    QJsonObject row{{"a",event.a},{"b",event.b},{"state",labels[m.state]},
                    {"first",event.first},{"last",event.last},{"time",event.worst},{"hits",event.hits}};
    if(m.state==Error){
        row["error"]=m.error;
        row["gapMm"]=QJsonValue::Null;row["overlapMm3"]=QJsonValue::Null;
    }else{
        row["gapMm"]=m.gap;row["overlapMm3"]=m.volume;
    }
    return row;
}
}

QJsonObject motionSweep(const Assembly& a,const Sequence& seq,int samples,double clearance){
    validateSequence(a,seq);
    require(samples>=2&&samples<=121,"Choose 2 to 121 uniformly spaced samples.");
    require(std::isfinite(clearance)&&clearance>=0&&clearance<=1000,"Choose a clearance of 0 to 1000 mm.");
    const auto base=rebuild(a);
    const int n=int(a.parts.size());
    std::vector<unsigned> drivers(n);
    for(size_t k=0;k<seq.tracks.size();++k)drivers[seq.tracks[k].joint]=1u<<k;
    std::vector<Pair> pairs;
    QJsonArray parts;
    for(int j=0;j<n;++j){
        const auto& c=a.parts[j];
        parts.append(QJsonObject{{"id",j+1},{"name",c.name}});
        if(c.parent>=0)drivers[j]|=drivers[c.parent];
    }
    // A driven ancestor common to both shapes only applies a shared rigid
    // transform. A change unique to either path can change their separation.
    // The XOR is valid because the parent graph is an ordered forest.
    for(int i=0;i<n;++i)for(int j=i+1;j<n;++j)
        pairs.push_back({i,j,drivers[i]^drivers[j],{},-1});
    std::array<double,16> previous{};
    std::array<std::vector<Event>,4> groups;
    std::array<int,4> totals{};
    int checked=0,skipped=0,reused=0,eventCount=0;
    QJsonArray frames;
    for(int f=0;f<samples;++f){
        const double time=seq.seconds*(double(f)/(samples-1));
        const auto pose=sequencePose(a,seq,time);
        const auto state=rebuild(pose,&base);
        unsigned changed=0;
        for(size_t k=0;k<seq.tracks.size();++k){
            const auto v=pose.parts[seq.tracks[k].joint].travel;
            if(v!=previous[k])changed|=1u<<k;
            previous[k]=v;
        }
        std::array<int,4> hits{};
        for(auto& pair:pairs){
            const State before=pair.previous.state;
            if(f==0||before==Error||(pair.relativeTracks&changed)){
                pair.previous=measure(*state.world[pair.i],*state.world[pair.j],clearance,checked,skipped);
            }else ++reused;
            const auto& m=pair.previous;
            if(m.state==Clear){pair.current=-1;continue;}
            ++hits[m.state];
            auto& events=groups[m.state];
            if(m.state!=before){
                ++eventCount;
                pair.current=-1;
                // Keep a bounded, deterministic prefix per severity. Counting and
                // exact measurements continue even after the output cap is hit.
                if(events.size()<maxEvents){
                    pair.current=int(events.size());
                    events.push_back({pair.i+1,pair.j+1,time,time,time,0,m});
                }
            }
            if(pair.current<0)continue;
            auto& e=events[pair.current];
            e.last=time;++e.hits;
            if((m.state==Interference&&m.volume>e.peak.volume)||
               (m.state!=Interference&&m.gap<e.peak.gap)){
                e.peak=m;e.worst=time;
            }
        }
        QJsonObject frame{{"time",time}};
        for(int i=0;i<4;++i){frame[counts[i]]=hits[i];totals[i]+=hits[i];}
        frames.append(frame);
    }
    QJsonArray events;
    for(const auto& group:groups)for(const auto& event:group){
        if(events.size()==maxEvents)break;
        events.append(describe(event));
    }
    QJsonObject result{{"schema","zerix.sweep/1"},{"parts",parts},{"samples",samples},{"seconds",seq.seconds},
        {"clearanceMm",clearance},{"pairs",int(pairs.size())},{"checked",checked},{"skipped",skipped},{"reused",reused},
        {"complete",totals[Error]==0},{"truncated",eventCount>maxEvents},{"eventCount",eventCount},
        {"events",events},{"frames",frames},{"sampledOnly",true},
        {"warning","Only sampled positions were checked. Event times bound observations, not continuous contact."}};
    for(int i=0;i<4;++i)result[counts[i]]=totals[i];
    return result;
}

void writeSweepReport(const QJsonObject& report,const QString& path){
    require(report["schema"]=="zerix.sweep/1","Expected a motion sweep report.");
    const auto ext=QFileInfo(path).suffix().toLower();
    QByteArray data;
    if(ext=="json")data=QJsonDocument(report).toJson();
    else if(ext=="csv"){
        data="A,B,State,First s,Last s,Worst s,Hits,Gap mm,Overlap mm3,Complete,Truncated,Event count\r\n";
        for(auto item:report["events"].toArray()){
            const auto row=item.toObject();
            auto scalar=[&](const char* key){
                auto v=row[key];return v.isDouble()?QByteArray::number(v.toDouble(),'g',17):QByteArray();
            };
            data+=scalar("a")+','+scalar("b")+','+row["state"].toString().toUtf8()+','+
                scalar("first")+','+scalar("last")+','+scalar("time")+','+scalar("hits")+','+
                scalar("gapMm")+','+scalar("overlapMm3")+','+(report["complete"].toBool()?"true":"false")+
                ','+(report["truncated"].toBool()?"true":"false")+','+QByteArray::number(report["eventCount"].toInt())+"\r\n";
        }
    }else throw std::runtime_error("Choose .csv or .json for a motion sweep.");
    QSaveFile out(path);
    require(out.open(QIODevice::WriteOnly)&&out.write(data)==data.size()&&out.commit(),"Cannot save the complete sweep report.");
}

QJsonObject sweepCli(const QStringList& args){
    require(args.size()==5||args.size()==6,"Use assembly sweep MODEL.zasm CLIP.zmotion SAMPLES CLEARANCE_MM [REPORT.csv|REPORT.json].");
    bool ok=false;
    const auto limit=args[4].toDouble(&ok);
    require(ok,"Enter a numeric clearance in mm.");
    require(args.size()!=6||(!QFileInfo::exists(args[5])&&!QFileInfo(args[5]).isSymLink()),"Choose a new report file.");
    const auto a=loadAssembly(args[1]);
    const auto clip=args[2]=="default"?defaultSequence(a):loadSequence(a,args[2]);
    auto report=motionSweep(a,clip,args[3].toInt(),limit);
    if(args.size()==6){writeSweepReport(report,args[5]);report["output"]=args[5];}
    return report;
}
}
