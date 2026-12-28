#include "Audit.h"
#include "Sequence.h"
#include "Exchange.h"
#include "SceneGlb.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

namespace zx {
namespace {
void require(bool ok,const QString& reason){
    if(!ok)throw std::runtime_error(reason.toStdString());
}
QString typeOf(const Component& c){return c.mate==4?"Hinge":"Slider";}
void save(const QString& path,const QByteArray& data){
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly)&&file.write(data)==data.size()&&file.commit(),
            "Cannot save the complete motion file. Check destination permissions.");
}
bool isStage(const Assembly& a){
    return a.parts.size()==15&&a.parts[5].name=="Carriage"&&a.parts[7].name=="Pivot arm"
           &&a.parts[5].mate==5&&a.parts[7].mate==4;
}
void fields(const QJsonObject& row,const QStringList& allowed){
    for(auto it=row.begin();it!=row.end();++it)
        require(allowed.contains(it.key()),"Unknown motion field "+it.key().left(40)+".");
}
}

void validateSequence(const Assembly& a,const Sequence& seq){
    require(seq.seconds>=.1&&seq.seconds<=120,"Choose a duration between 0.1 and 120 seconds.");
    require(!seq.tracks.empty()&&seq.tracks.size()<=16,"Select 1 to 16 joint tracks.");
    QSet<int> seen;
    int segments=0;
    for(const auto& track:seq.tracks){
        const int j=track.joint;
        require(j>=0&&j<int(a.parts.size())&&!seen.contains(j),"Use each existing joint ID at most once.");
        seen.insert(j);
        const auto& c=a.parts[j];
        const auto label=QString("Track %1 (%2) ").arg(j+1).arg(c.name);
        require((c.mate==4||c.mate==5)&&c.parent>=0&&c.parent<j,label+"requires a hinge or slider.");
        require(track.keys.size()>=2&&track.keys.size()<=64,label+"needs 2 to 64 keys.");
        require(track.keys.front().time==0&&track.keys.back().time==seq.seconds,
                label+"must start at zero and end at the clip duration.");
        double previous=-1,position=0;
        for(const auto& key:track.keys){
            require(key.time>=0&&key.time<=seq.seconds&&key.time-previous>=.001-1.e-12,
                    label+"needs increasing times separated by at least 1 ms.");
            require(std::isfinite(key.value)&&std::abs(key.value)<=1.e6&&key.value>=c.lower&&key.value<=c.upper,
                    label+QString("must stay within %1 to %2 %3.").arg(c.lower).arg(c.upper).arg(c.mate==4?"deg":"mm"));
            if(previous>=0){
                segments+=c.mate==4?std::max(1,int(std::ceil(std::abs(key.value-position)/90.))):1;
                require(segments<=4096,"Reduce the angular travel or key count to at most 4096 motion segments.");
            }
            previous=key.time;position=key.value;
        }
    }
}

Sequence defaultSequence(const Assembly& a){
    Sequence seq;
    if(a.parts.size()==6&&a.title=="Twin shuttle"&&a.parts[1].name=="Slider A"&&a.parts[3].name=="Slider B"){
        auto fits=[](const Component& p){return p.mate==5&&p.axis=="X"&&p.lower<=0&&p.upper>=60;};
        if(fits(a.parts[1])&&fits(a.parts[3])){
            seq=shuttleMotion();
            validateSequence(a,seq);
            return seq;
        }
    }
    if(a.parts.size()==3&&a.title=="Dash fixture"&&a.parts[1].name=="Slider"&&a.parts[2].name=="Stop"
        &&a.parts[1].mate==5&&a.parts[1].axis=="X"&&a.parts[1].lower<=0&&a.parts[1].upper>=60){
        seq.seconds=1.2;
        seq.tracks.push_back({1,{{0,0},{.57,0},{.63,60},{1.2,60}}});
        validateSequence(a,seq);
        return seq;
    }
    for(int j=0;j<int(a.parts.size())&&seq.tracks.size()<16;++j){
        const auto& c=a.parts[j];
        if(c.mate!=4&&c.mate!=5)continue;
        MotionTrack track{j,{{0,c.travel},{2,std::lerp(c.lower,c.upper,c.travel>std::midpoint(c.lower,c.upper)?.2:.8)},{4,c.travel}}};
        if(isStage(a)){
            if(j==5)track.keys=std::vector<MotionKey>{{0,10},{1,82},{2,82},{3,10},{4,10}};
            if(j==7)track.keys=std::vector<MotionKey>{{0,-30},{1,-30},{2,105},{3,105},{4,-30}};
        }
        // The example keeps the tool raised while travelling between stations.
        if(a.parts.size()>=16&&a.parts[4].name=="Shoulder link"&&a.parts[8].name=="Elbow link"){
            if(j==4&&c.mate==4)track.keys=std::vector<MotionKey>{{0,-45},{.5,-45},{1.8,45},{2.2,45},{3.5,-45},{4,-45}};
            if(j==8&&c.mate==4)track.keys=std::vector<MotionKey>{{0,60},{.5,60},{1.8,-60},{2.2,-60},{3.5,60},{4,60}};
            if(j==12&&c.mate==5)track.keys=std::vector<MotionKey>{{0,-35},{.5,0},{1.8,0},{2,-35},{2.2,0},{3.5,0},{4,-35}};
            if(j==13&&c.mate==4)track.keys=std::vector<MotionKey>{{0,-15},{.5,-15},{1.8,15},{2.2,15},{3.5,-15},{4,-15}};
        }
        for(auto& k:track.keys)k.value=std::clamp(k.value,c.lower,c.upper);
        seq.tracks.push_back(std::move(track));
    }
    validateSequence(a,seq);
    return seq;
}

double trackValue(const MotionTrack& track,double time){
    require(!track.keys.empty()&&std::isfinite(time),"Choose a valid track and time.");
    const auto& keys=track.keys;
    auto b=std::lower_bound(keys.begin(),keys.end(),time,[](const MotionKey& k,double t){return k.time<t;});
    if(b==keys.begin())return b->value;
    if(b==keys.end())return keys.back().value;
    const auto& a=*(b-1);
    return std::lerp(a.value,b->value,(time-a.time)/(b->time-a.time));
}

Assembly sequencePose(const Assembly& a,const Sequence& seq,double time){
    validateSequence(a,seq);
    require(time>=0&&time<=seq.seconds,"Choose a time inside the clip.");
    auto pose=a;
    for(const auto& track:seq.tracks)pose.parts[track.joint].travel=trackValue(track,time);
    return pose;
}

QJsonObject sequenceJson(const Assembly& a,const Sequence& seq){
    validateSequence(a,seq);
    QJsonArray tracks;
    for(const auto& track:seq.tracks){
        const auto& c=a.parts.at(track.joint);
        QJsonArray keys;
        for(const auto& k:track.keys)keys.append(QJsonObject{{"time",k.time},{"value",k.value}});
        tracks.append(QJsonObject{{"joint",track.joint+1},{"name",c.name},{"type",typeOf(c)},
                                  {"axis",c.axis},{"keys",keys}});
    }
    return {{"schema","zerix.motion/1"},{"seconds",seq.seconds},{"tracks",tracks}};
}

Sequence sequenceFromJson(const Assembly& a,const QJsonObject& obj){
    fields(obj,{"schema","seconds","tracks"});
    require(obj["schema"]=="zerix.motion/1","Expected a Zerix motion document v1.");
    Sequence seq;seq.seconds=obj["seconds"].toDouble(-1);
    const auto tracks=obj["tracks"].toArray();
    require(tracks.size()<=16,"Choose up to 16 tracks.");
    for(const auto& item:tracks){
        const auto row=item.toObject();
        fields(row,{"joint","name","type","axis","keys"});
        const int id=row["joint"].toInt(-1);
        require(id>0&&id<=int(a.parts.size()),"Unknown motion joint.");
        const auto& c=a.parts[id-1];
        require(row["name"]==c.name&&row["type"]==typeOf(c)&&row["axis"]==c.axis,
                QString("Joint %1 does not match the saved name, type and axis. Check the source assembly.").arg(id));
        const auto keys=row["keys"].toArray();
        require(keys.size()<=64,"Use at most 64 keys per joint.");
        MotionTrack track{id-1,{}};
        for(const auto& entry:keys){
            const auto key=entry.toObject();
            require(key.size()==2&&key["time"].isDouble()&&key["value"].isDouble(),
                    "Each key needs exactly two numbers, time and value.");
            track.keys.push_back({key["time"].toDouble(),key["value"].toDouble()});
        }
        seq.tracks.push_back(std::move(track));
    }
    validateSequence(a,seq);
    return seq;
}

Sequence loadSequence(const Assembly& a,const QString& path){
    QFile file(path);
    require(QFileInfo(path).suffix().toLower()=="zmotion"&&file.open(QIODevice::ReadOnly),
            "Open an existing .zmotion file.");
    const auto data=file.read(512*1024+1);
    require(!data.isEmpty()&&data.size()==file.size()&&data.size()<=512*1024,
            "Expected a complete motion document up to 512 KiB.");
    return sequenceFromJson(a,QJsonDocument::fromJson(data).object());
}
void saveSequence(const Assembly& a,const Sequence& seq,const QString& path){
    require(QFileInfo(path).suffix().toLower()=="zmotion","Choose a .zmotion file.");
    save(path,QJsonDocument(sequenceJson(a,seq)).toJson());
}

QJsonObject sequenceReport(const Assembly& a,const Sequence& seq,int point,int samples,int other){
    validateSequence(a,seq);
    require(point>=0&&point<int(a.parts.size()),"Choose an existing component to trace.");
    require(other>=-1&&other<int(a.parts.size())&&other!=point,"Choose a distinct clearance reference.");
    require(samples>=2&&samples<=121,"Choose 2 to 121 evenly spaced samples.");
    const auto base=rebuild(a);
    QJsonArray rows;
    double distance=0,minGap=std::numeric_limits<double>::infinity(),maxOverlap=0;
    Vec prev;
    int contacts=0,interferences=0;
    for(int i=0;i<samples;++i){
        const double time=seq.seconds*(double(i)/(samples-1));
        auto pose=sequencePose(a,seq,time);
        auto state=rebuild(pose,&base);
        const auto p=state.poses[point].origin;
        if(i)distance+=std::hypot(p.x-prev.x,p.y-prev.y,p.z-prev.z);
        prev=p;
        QJsonObject row{{"time",time},{"originMm",QJsonArray{p.x,p.y,p.z}},{"pathMm",distance}};
        if(other>=0){
            auto pair=inspectPair(*state.world[point],*state.world[other]);
            require(std::isfinite(pair.distance)&&pair.distance>=0&&std::isfinite(pair.volume)&&pair.volume>=0,
                    "Invalid clearance measurement. No report was produced.");
            const auto status=pairState(pair);
            minGap=std::min(minGap,pair.distance);maxOverlap=std::max(maxOverlap,pair.volume);
            contacts+=status=="Contact";interferences+=status=="Interference";
            row["state"]=status;row["gapMm"]=pair.distance;row["overlapMm3"]=pair.volume;
        }
        rows.append(row);
    }
    QJsonObject result{{"id",point+1},{"samples",samples},{"seconds",seq.seconds},{"rows",rows},
                       {"sampledLengthMm",distance},{"frame","World component origin. Samples can miss motion and collisions."}};
    if(other>=0){
        result["other"]=other+1;result["minGapMm"]=minGap;result["maxOverlapMm3"]=maxOverlap;
        result["contacts"]=contacts;result["interferences"]=interferences;
    }
    return result;
}

void writeSequenceReport(const QJsonObject& r,const QString& path){
    require(QFileInfo(path).suffix().toLower()=="csv","Use .csv for trajectory data.");
    const bool compare=r.contains("other");
    QByteArray data="Time s,X mm,Y mm,Z mm,Sampled length mm";
    if(compare)data+=",State,Gap mm,Overlap mm3";
    data+="\r\n";
    for(auto value:r["rows"].toArray()){
        const auto row=value.toObject();
        auto scalar=[](const QJsonValue& v){return QByteArray::number(v.toDouble(),'g',17);};
        data+=scalar(row["time"]);
        for(auto p:row["originMm"].toArray())data+=','+scalar(p);
        data+=','+scalar(row["pathMm"]);
        if(compare)data+=','+row["state"].toString().toUtf8()+','+scalar(row["gapMm"])+','+scalar(row["overlapMm3"]);
        data+="\r\n";
    }
    save(path,data);
}

QJsonObject sequenceCli(const QStringList& args){
    require(args.size()>=3,"Use assembly sequence MODEL.zasm CLIP.zmotion.");
    const auto a=loadAssembly(args[1]);
    const bool preset=args[2]=="default";
    const auto seq=preset?defaultSequence(a):loadSequence(a,args[2]);
    auto answer=sequenceJson(a,seq);
    auto dest=[](const QString& name){
        require(!QFileInfo::exists(name)&&!QFileInfo(name).isSymLink(),"Choose a new output file.");return name;
    };
    if(args.size()==3)return answer;
    if(args.size()>=6){
        require(args.size()<=8&&args[3]=="trace","Use trace ID SAMPLES [OTHER_ID] [OUTPUT.csv].");
        auto id=[&](int i){
            int n=args[i].toInt();require(n>=1&&n<=int(a.parts.size()),"Unknown component ID.");return n-1;
        };
        bool file=args.last().endsWith(".csv",Qt::CaseInsensitive);
        const int n=int(args.size())-int(file);
        require(n>=6&&n<=7,"Use trace ID SAMPLES [OTHER_ID] [OUTPUT.csv].");
        auto report=sequenceReport(a,seq,id(4),args[5].toInt(),n==7?id(6):-1);
        if(file){writeSequenceReport(report,dest(args.last()));report["output"]=args.last();}
        return report;
    }
    const auto path=dest(args.last());
    const auto ext=QFileInfo(path).suffix().toLower();
    if(args.size()==4&&ext=="zmotion"){
        rebuild(a);saveSequence(a,seq,path);
    }else if(args.size()==4&&ext=="glb"){
        writeSequenceGlb(a,rebuild(a),seq,nativePath(path));
    }else if(args.size()==5&&ext=="zasm"){
        bool ok=false;double time=args[3].toDouble(&ok);
        require(ok,"Enter a time in seconds.");
        auto pose=sequencePose(a,seq,time);
        answer=assemblyStats(pose,rebuild(pose));answer["time"]=time;
        saveAssembly(pose,path);
    }else throw std::runtime_error("Choose OUTPUT.zmotion, OUTPUT.glb or TIME OUTPUT.zasm.");
    answer["output"]=path;
    return answer;
}
}
