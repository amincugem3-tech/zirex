#include "Audit.h"
#include "ThreeMF.h"
#include "Assembly.h"
#include "Sequence.h"
#include "Sweep.h"
#include "Guard.h"
#include "DraftDemo.h"
#include "HousingDemo.h"
#include "Parameters.h"
#include "Clash.h"
#include "SectionStudy.h"
#include "MassProperties.h"
#include "TravelStudy.h"
#include "ProfileDxf.h"
#include "CutLayout.h"
#include "Calibration.h"
#include "Exchange.h"
#include "sqlite/Project.h"
#include "SceneGlb.h"
#include "AssemblySheet.h"
#include <QFile>
#include <QMap>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
constexpr int maxParts=96;
constexpr int maxStep=32*1024*1024;
constexpr int maxFile=64*1024*1024;
constexpr double rad=std::numbers::pi/180.;
void check(bool valid,const QString& error) {
    if(!valid) throw std::runtime_error(error.toStdString());
}
QByteArray readLimited(const QString& path,int limit){
    QFile file(path);
    check(file.open(QIODevice::ReadOnly)&&file.size()>0&&file.size()<=limit,"Empty, oversized or inaccessible file.");
    auto data=file.read(limit+1);
    check(data.size()==file.size()&&data.size()<=limit,"Cannot finish reading input.");
    return data;
}
void saveBytes(const QString& path,const QByteArray& data){
    QSaveFile f(path);
    check(f.open(QIODevice::WriteOnly)&&f.write(data)==data.size()&&f.commit(),"Cannot save output. Check folder permissions.");
}
Vec rotate(const Pose& p,Vec v){
    const auto& m=p.rotation;
    return {m[0]*v.x+m[1]*v.y+m[2]*v.z,m[3]*v.x+m[4]*v.y+m[5]*v.z,m[6]*v.x+m[7]*v.y+m[8]*v.z};
}
Pose relative(const Pose& p,Vec shift,Vec angles){
    const double x=angles.x*rad,y=angles.y*rad,z=angles.z*rad;
    const double a=cos(x),b=sin(x),c=cos(y),d=sin(y),e=cos(z),f=sin(z);
    Vec local=rotate(p,shift);
    Pose r;
    r.origin={p.origin.x+local.x,p.origin.y+local.y,p.origin.z+local.z};
    auto u=rotate(p,{e*c,f*c,-d});
    auto v=rotate(p,{e*d*b-f*a,f*d*b+e*a,c*b});
    auto w=rotate(p,{e*d*a+f*b,f*d*a-e*b,c*a});
    r.rotation={u.x,v.x,w.x,u.y,v.y,w.y,u.z,v.z,w.z};
    return r;
}
Vec anchor(const Feature& shape,const Geometry& g,const QString& name,int index){
    Vec middle{(g.low.x+g.high.x)*.5,(g.low.y+g.high.y)*.5,(g.low.z+g.high.z)*.5};
    if(name=="Origin")return {};
    if(name=="Center")return middle;
    if(name=="Top"||name=="Bottom")return {middle.x,middle.y,name=="Top"?g.high.z:g.low.z};
    if(name=="Left"||name=="Right")return {name=="Left"?g.low.x:g.high.x,middle.y,middle.z};
    if(name=="Front"||name=="Back")return {middle.x,name=="Front"?g.low.y:g.high.y,middle.z};
    if(name=="Shoulder"&&(shape.kind==Kind::Shaft||shape.kind==Kind::Bolt||shape.kind==Kind::Flange))
        return {0,0,shape.height};
    if(shape.kind==Kind::Loft){
        if(name=="Inlet")return {};
        if(name=="Outlet")return {shape.shiftX,shape.shiftY,shape.height};
    }
    if(name.startsWith("CutTop.")||name.startsWith("CutFloor.")){
        const auto key=name.section('.',1);
        for(const auto& cut:shape.cuts){
            if(QString::fromStdString(cut.key)!=key)continue;
            check(!cut.suppressed,"Enable the cut '"+key+"' or reattach its dependent components.");
            const double floor=cut.depth>0?shape.height-cut.depth:0.;
            return {cut.x,cut.y,name.startsWith("CutTop.")?shape.height:floor};
        }
        throw std::runtime_error(("Unknown cut anchor '"+key.left(32)+"'.").toStdString());
    }
    if(name=="Hole"||name=="HoleTop"){
        int count=shape.kind==Kind::Gear?shape.webHoles:
                  shape.kind==Kind::Flange||shape.kind==Kind::Plate?shape.count:0;
        check(index>=0&&index<count,"The referenced hole does not exist. Reattach the component.");
        const double z=name=="HoleTop"?shape.height:0;
        if(shape.kind==Kind::Plate)return {(index-(count-1)*.5)*shape.pitch,0,z};
        const double angle=2*std::numbers::pi*index/count;
        return {.5*shape.pitch*std::cos(angle),.5*shape.pitch*std::sin(angle),z};
    }
    throw std::runtime_error("This attachment point is unavailable on the chosen feature.");
}

// A joint operates in its parent's local axes. Align the selected point on
// the rotated child, so an off-centre pivot stays put throughout the motion.
Pose attachedPose(const Component& c,const Geometry& local,const Component& parent,
                  const Geometry& support,const Pose& reference){
    auto to=anchor(parent.shape,support,c.target,c.hole);
    auto from=anchor(c.shape,local,c.source,c.sourceHole);
    Vec axis{double(c.axis=="X"),double(c.axis=="Y"),double(c.axis=="Z")};
    const double d=c.mate==5?c.travel:0;
    Vec pivot{to.x+c.offset.x+d*axis.x,to.y+c.offset.y+d*axis.y,to.z+c.offset.z+d*axis.z};
    const double t=c.mate==4?c.travel:0;
    auto frame=relative(reference,pivot,{axis.x*t,axis.y*t,axis.z*t});
    auto pose=relative(frame,{},c.angles);
    auto shift=rotate(pose,from);
    pose.origin.x-=shift.x;pose.origin.y-=shift.y;pose.origin.z-=shift.z;
    return pose;
}
void addJointFields(QJsonObject& row,const Component& c){
    if(c.mate<3)return;
    row["source"]=c.source;row["target"]=c.target;row["sourceHole"]=c.sourceHole;
    if(c.mate>=4){
        row["axis"]=c.axis;row["travel"]=c.travel;
        row["lower"]=c.lower;row["upper"]=c.upper;
    }
}
QJsonArray vectorValue(Vec v){return {v.x,v.y,v.z};}
const QStringList ruleNames{"Horizontal","Vertical","FixX","FixY","DeltaX","DeltaY","Length"};
QJsonArray writeConstraints(const Feature& f){
    QJsonArray rows;
    for(const auto& r:f.constraints)
        rows.append(QJsonObject{{"rule",ruleName(r.rule)},{"a",r.a},{"b",r.b},{"value",r.value}});
    return rows;
}
QJsonObject shapeValue(const Feature& f){
    QJsonArray vertices;
    for(auto p:f.points)vertices.append(QJsonArray{p.x,p.y});
    QJsonObject shape{{"kind",kinds().value(int(f.kind))},{"length",f.length},{"width",f.width},
        {"height",f.height},{"fillet",f.fillet},{"bore",f.bore},{"diameter",f.diameter},
        {"pitch",f.pitch},{"count",f.count},{"webHoles",f.webHoles},{"hub",f.hub},{"rise",f.rise},{"module",f.module},{"points",vertices}};
    if(f.kind==Kind::Loft){
        shape["midX"]=f.midX;shape["midY"]=f.midY;
        shape["endX"]=f.endX;shape["endY"]=f.endY;
        shape["shiftX"]=f.shiftX;shape["shiftY"]=f.shiftY;
        shape["twist"]=f.twist;shape["wall"]=f.wall;
    }
    if(f.kind==Kind::Lathe)shape["sweep"]=f.sweep;
    if(f.kind==Kind::Sheet){
        shape["kFactor"]=f.kFactor;
        shape["bends"]=bendRows(f);
    }
    if(!f.cuts.empty())shape["cuts"]=cutRows(f);
    if(!f.constraints.empty())shape["constraints"]=writeConstraints(f);
    return shape;
}
double number(QJsonValue v){
    double n=v.toDouble(1e12);
    check(std::isfinite(n)&&std::abs(n)<=1000000,"Expected a finite number in the design range.");
    return n;
}
int integer(QJsonValue v){
    double n=number(v);
    check(n==std::trunc(n),"Expected an integer.");
    return int(n);
}
Vec vectorFrom(QJsonValue v){
    auto a=v.toArray();check(a.size()==3,"Invalid transform.");
    return {number(a[0]),number(a[1]),number(a[2])};
}
Feature shapeFrom(const QJsonObject& o){
    const int k=kinds().indexOf(o["kind"].toString());
    check(k>=0,"Unknown model type.");
    auto f=preset(Kind(k)).shape;
    auto read=[&](const char* key,double& value){ if(o.contains(key))value=number(o[key]); };
    read("length",f.length);read("width",f.width);read("height",f.height);read("fillet",f.fillet);
    read("bore",f.bore);read("diameter",f.diameter);read("pitch",f.pitch);read("hub",f.hub);
    read("rise",f.rise);read("module",f.module);
    if(o.contains("count"))f.count=integer(o["count"]);
    if(o.contains("webHoles"))f.webHoles=integer(o["webHoles"]);
    if(f.kind==Kind::Sheet){
        f.length=number(o["length"]);f.width=number(o["width"]);f.height=number(o["height"]);
        f.kFactor=number(o["kFactor"]);
        readBends(f,o["bends"]);
    }else check(!o.contains("kFactor")&&!o.contains("bends"),"Bends and K-factor require Sheet stock.");
    if(o.contains("points")){
        check(o["points"].isArray()&&o["points"].toArray().size()<=256,"Invalid polygon.");
        f.points.clear();
        for(auto point:o["points"].toArray()){
            auto p=point.toArray();check(p.size()==2,"Invalid sketch point.");
            f.points.push_back({number(p[0]),number(p[1]),0});
        }
    }
    if(f.kind==Kind::Loft){
        read("midX",f.midX);read("midY",f.midY);read("endX",f.endX);read("endY",f.endY);
        read("shiftX",f.shiftX);read("shiftY",f.shiftY);read("twist",f.twist);read("wall",f.wall);
    }
    if(f.kind==Kind::Lathe)read("sweep",f.sweep);
    if(o.contains("cuts")){
        check((f.kind==Kind::Plate||f.kind==Kind::Sketch)&&o["cuts"].isArray()&&o["cuts"].toArray().size()<=32,
              "Use up to 32 cuts on a plate or extruded sketch.");
        for(auto entry:o["cuts"].toArray()){
            const auto row=entry.toObject();
            const auto kind=QStringList{"Hole","Pocket","Slot"}.indexOf(row["kind"].toString());
            check(kind>=0&&row["key"].isString()&&row["suppressed"].isBool(),"Invalid machining operation.");
            CutFeature cut;
            cut.key=row["key"].toString().toStdString();
            cut.kind=CutKind(kind);
            cut.suppressed=row["suppressed"].toBool();
            cut.x=number(row["x"]);cut.y=number(row["y"]);
            cut.width=number(row["width"]);cut.depth=number(row["depth"]);
            if(cut.kind!=CutKind::Hole){
                cut.length=number(row["length"]);cut.angle=number(row["angle"]);
            }else check(!row.contains("length")&&!row.contains("angle"),"Holes use width for diameter.");
            f.cuts.push_back(std::move(cut));
        }
        validateCuts(f.cuts);
    }
    if(o.contains("constraints")){
        check(isProfile(f.kind)&&o.contains("points")&&o["constraints"].isArray()&&o["constraints"].toArray().size()<=512,
              "Use up to 512 constraints on an explicit Sketch or Lathe profile.");
        for(auto entry:o["constraints"].toArray()){
            const auto row=entry.toObject();
            int id=ruleNames.indexOf(row["rule"].toString());
            check(id>=0,"Unknown sketch constraint.");
            f.constraints.push_back({Rule(id),integer(row["a"]),integer(row["b"]),number(row["value"])});
        }
        f.points=solveSketch(f.points,f.constraints).points;
    }
    return f;
}
QString cleanName(const QString& name){
    check(!name.trimmed().isEmpty()&&name.size()<=120,"Choose a name of 1 to 120 characters.");
    for(auto c:name)check(c.unicode()>=32,"Control characters are not allowed in names.");
    return name.trimmed();
}
void validateComponent(const Component& c,int index){
    cleanName(c.name);
    if(c.shape.kind==Kind::Sheet){
        check(c.shape.points.empty(),"Sheet stock requires straight segments and bends.");
        sheetPlan(c.shape);
    }else check(c.shape.bends.empty(),"Invalid stock for a bend.");
    if(!c.shape.cuts.empty()){
        check(c.shape.kind==Kind::Plate||c.shape.kind==Kind::Sketch,"Invalid stock for a cut.");
        validateCuts(c.shape.cuts);
    }
    check(c.density>0&&c.density<=30&&c.rgb<=0xffffff,"Invalid material.");
    check(c.parent>=-1&&c.parent<index,"Attach only to a component above this one.");
    check(c.mate>=0&&c.mate<=5&&(c.parent>=0||!c.mate),"Select a valid mate reference.");
    if(c.mate>=3){
        check(c.sourceHole>=0&&c.sourceHole<64,"Invalid child hole.");
        if(c.mate>=4){
            check(c.axis=="X"||c.axis=="Y"||c.axis=="Z","Choose a valid joint axis.");
            check(c.lower>=-1.e6&&c.lower<c.upper&&c.upper<=1.e6,"Choose increasing joint limits.");
            check(c.lower<=c.travel&&c.travel<=c.upper,"The joint position exceeds its limits.");
        }
    }
    check(c.hole>=0&&c.hole<64,"Invalid hole index.");
    check(c.shape.count>=0&&c.shape.count<=96,"Count out of range.");
    check(c.shape.kind!=Kind::Step||(!c.step.isEmpty()&&c.step.size()<=maxStep),"Invalid embedded STEP data.");
    for(auto n:{c.offset.x,c.offset.y,c.offset.z,c.angles.x,c.angles.y,c.angles.z})
        check(std::isfinite(n)&&std::abs(n)<=1000000,"Transform out of range.");
}
QByteArray keyFor(const Component& c){
    if(c.shape.kind==Kind::Step)return QCryptographicHash::hash(c.step,QCryptographicHash::Sha256);
    auto value=shapeValue(c.shape);
    // K only changes the developed length. Keep the existing folded solid.
    value.remove("kFactor");
    auto source=QJsonDocument(value).toJson(QJsonDocument::Compact);
    return QCryptographicHash::hash(source,QCryptographicHash::Sha256);
}
Geometry localBody(const Component& c){
    if(c.shape.kind!=Kind::Step)return makeFeature(c.shape);
    QTemporaryDir tmp;check(tmp.isValid(),"No space for STEP transfer.");
    auto file=tmp.filePath("solid.step");
    saveBytes(file,c.step);
    return readStep(nativePath(file));
}
QString csvCell(QString text){
    if(QString("=+-@").contains(text.trimmed().at(0)))text.prepend(QChar(39));
    return QString("\"")+text.replace("\"","\"\"")+"\"";
}
}
Vec worldAnchor(const Assembly& a,const Build& b,int index,const QString& point,int hole,Vec offset){
    check(index>=0 && index<int(a.parts.size()),"Unknown component ID.");
    auto v=anchor(a.parts[index].shape,*b.local.at(index),point,hole);
    return relative(b.poses.at(index),{v.x+offset.x,v.y+offset.y,v.z+offset.z},{}).origin;
}
QString ruleName(Rule rule){return ruleNames.at(int(rule));}
void driveDimension(Feature& shape,int index,double value){
    check(isProfile(shape.kind)&&index>=0&&index<int(shape.constraints.size()),"Unknown profile dimension.");
    auto rules=shape.constraints;
    auto& r=rules[index];
    check(r.rule!=Rule::Horizontal&&r.rule!=Rule::Vertical,"Alignment has no driving value.");
    r.value=value;
    auto result=solveSketch(shape.points,rules);
    shape.points=std::move(result.points);
    shape.constraints=std::move(rules);
}
QStringList kinds(){return {"Plate","Cylinder","Flange","Bolt","Nut","Gear","Sketch","Shaft","Lathe","Loft","STEP","Sheet"};}
Component preset(Kind kind){
    Component c;c.name=kinds().value(int(kind));
    auto& f=c.shape;f.kind=kind;
    switch(kind){
    case Kind::Plate:f.fillet=5;break;
    case Kind::Cylinder:f.length=40;f.bore=16;f.height=24;break;
    case Kind::Flange:f.length=100;f.height=10;f.bore=25;f.hub=48;f.rise=12;f.pitch=76;f.count=6;f.diameter=9;break;
    case Kind::Bolt:f.length=8;f.height=20;f.hub=13;f.rise=5.3;c.rgb=0xb3c5d1;c.density=7.85;break;
    case Kind::Nut:f.length=13;f.bore=8;f.height=6.5;c.rgb=0x8e9ba8;c.density=7.85;break;
    case Kind::Gear:f.count=24;f.module=2;f.bore=12;f.pitch=30;f.diameter=6;c.rgb=0xd09546;c.density=7.85;break;
    case Kind::Sketch:f.points={{-35,-25},{35,-25},{35,-8},{-12,-8},{-12,25},{-35,25}};break;
    case Kind::Shaft:f.length=30;f.height=32;f.hub=18;f.rise=24;c.rgb=0x9aaab7;c.density=7.85;break;
    case Kind::Lathe:
        f.points={{10,0},{28,0},{30,2},{30,7},{28,9},{18,9},{18,24},{16,26},{10,26}};
        c.rgb=0x508ba3;c.density=7.85;break;
    case Kind::Loft:f.length=74;f.width=62;f.height=68;c.rgb=0xba7334;break;
    case Kind::Sheet:
        f.length=22;f.width=55;f.height=2;
        f.bends={{90,4,28},{-90,4,56},{-90,4,28},{90,4,22}};
        c.rgb=0x47899f;c.density=7.85;break;
    case Kind::Step:break;
    }
    return c;
}
Assembly driveDemo(){
    Assembly a;a.title="Twin gear drive";
    auto base=preset(Kind::Plate);base.name="Bed plate";base.rgb=0x345975;
    base.shape.length=147;base.shape.width=96;base.shape.height=10;base.shape.fillet=12;
    a.parts.push_back(base);
    for(int i=0;i<2;++i){
        double x=i?33.6:-20.4;
        auto ring=preset(Kind::Cylinder);ring.name=i?"Pinion spacer":"Wheel spacer";ring.rgb=0x94a9bb;
        ring.shape.length=i?32:52;ring.shape.bore=14.2;ring.shape.height=5;
        ring.parent=0;ring.mate=1;ring.offset.x=x;
        int idx=int(a.parts.size());a.parts.push_back(ring);
        auto gear=preset(Kind::Gear);gear.name=i?"Pinion · 18T":"Gear · 30T";gear.rgb=i?0x638da5:0xd89336;
        gear.shape.count=i?18:30;gear.shape.module=2.25;gear.shape.bore=14.2;gear.shape.height=13;
        if(!i){gear.shape.webHoles=6;gear.shape.diameter=10;gear.shape.pitch=42;}
        gear.angles.z=i?10:0;gear.parent=idx;gear.mate=1;
        a.parts.push_back(gear);
        auto pin=preset(Kind::Bolt);pin.name=i?"Pinion axle":"Wheel axle";pin.rgb=0xbac8d0;
        pin.shape.length=14;pin.shape.height=18.5;pin.shape.hub=19;pin.shape.rise=5;
        pin.parent=idx;pin.angles.z=30;
        a.parts.push_back(pin);
    }
    for(int x:{-61,61})for(int y:{-36,36}){
        auto foot=preset(Kind::Cylinder);foot.name="Mount washer";foot.shape.length=15;foot.shape.bore=8.2;
        foot.shape.height=2;foot.parent=0;foot.mate=1;foot.offset={double(x),double(y),0};foot.rgb=0x1d333e;
        int idx=int(a.parts.size());a.parts.push_back(foot);
        auto cap=preset(Kind::Bolt);cap.name="M8 fixing";cap.parent=idx;cap.shape.height=2;cap.shape.hub=12;
        cap.shape.rise=4;cap.angles.z=15;a.parts.push_back(cap);
    }
    return a;
}
Assembly flangeDemo(){
    Assembly a;a.title="Flange coupling";
    auto flange=preset(Kind::Flange);flange.name="Lower flange";flange.shape.rise=0;flange.rgb=0x345975;
    a.parts.push_back(flange);
    flange.name="Upper flange";flange.rgb=0x458aab;flange.parent=0;flange.mate=1;flange.shape.rise=14;
    a.parts.push_back(flange);
    auto stem=preset(Kind::Shaft);stem.shape.length=24.8;stem.shape.height=34;stem.shape.hub=19;
    stem.shape.rise=19;stem.shape.bore=8;stem.parent=0;stem.name="Output shaft";stem.rgb=0xd59038;
    a.parts.push_back(stem);
    for(int i=0;i<6;++i){
        auto bolt=preset(Kind::Bolt);bolt.parent=0;bolt.mate=2;bolt.hole=i;bolt.name="M8 bolt";
        bolt.shape.height=28;bolt.offset.z=-8;bolt.angles.z=30*i;a.parts.push_back(bolt);
        auto nut=preset(Kind::Nut);nut.parent=0;nut.mate=2;nut.hole=i;nut.offset.z=-6.5;nut.name="M8 nut";
        nut.shape.bore=8.1;nut.angles.z=30*i;a.parts.push_back(nut);
    }
    return a;
}
Assembly bracketDemo(){
    Assembly a;a.title="Parametric angle bracket";
    auto bracket=preset(Kind::Sketch);
    bracket.name="Angle bracket";bracket.rgb=0x437a97;
    auto& f=bracket.shape;
    f.height=25;
    f.points={{0,0},{60,0},{60,10},{10,10},{10,40},{0,40}};
    f.constraints={{Rule::FixX,0,0,0},{Rule::FixY,0,0,0},
        {Rule::DeltaX,0,1,60},{Rule::DeltaY,0,5,40},
        {Rule::DeltaY,0,2,10},{Rule::DeltaX,0,3,10},
        {Rule::Horizontal,0,1},{Rule::Vertical,1,2},{Rule::Horizontal,2,3},
        {Rule::Vertical,3,4},{Rule::Horizontal,4,5},{Rule::Vertical,5,0}};
    a.parts.push_back(bracket);
    return a;
}
Assembly bearingDemo(){
    Assembly a;a.title="Roller bearing   /   Cutaway";
    auto race=preset(Kind::Lathe);race.name="Outer race";race.rgb=0x285578;
    auto& f=race.shape;f.sweep=276;race.angles.z=3;
    f.points={{43,0},{56,0},{56,6},{53,6},{53,18},{56,18},{56,24},{43,24}};
    // The driving radii and shoulders remain aligned when a dimension changes.
    f.constraints={{Rule::FixX,0,0,43},{Rule::FixY,0,0,0},{Rule::FixX,1,1,56},
        {Rule::FixX,3,3,53},{Rule::FixY,2,2,6},{Rule::FixY,4,4,18},{Rule::FixY,6,6,24},
        {Rule::Vertical,1,5}};
    for(int i=0;i<8;i++)f.constraints.push_back({i%2?Rule::Vertical:Rule::Horizontal,i,(i+1)%8});
    a.parts.push_back(race);
    auto hub=preset(Kind::Lathe);hub.name="Inner race";hub.rgb=0x8eacbf;
    hub.shape.points={{15,1},{16,0},{25,0},{26,1},{26,23},{25,24},{16,24},{15,23}};
    a.parts.push_back(hub);
    for(int i=0;i<12;++i){
        double theta=2*std::numbers::pi*i/12;
        auto roller=preset(Kind::Cylinder);roller.name=QString("Roller %1").arg(i+1,2,10,QChar('0'));
        roller.shape.length=16.8;roller.shape.height=20;roller.shape.bore=5;
        roller.density=7.85;roller.rgb=0xd39439;roller.offset={34.5*std::cos(theta),34.5*std::sin(theta),2};
        a.parts.push_back(roller);
    }
    return a;
}
Component embedStep(const QString& path){
    auto c=preset(Kind::Step);c.name=QFileInfo(path).completeBaseName();
    c.step=readLimited(path,maxStep);
    return c;
}
Component fromProject(const QString& path){
    auto p=loadProject(nativePath(path)).part();
    auto c=preset(p.profile==Part::Profile::Plate?Kind::Plate:Kind::Cylinder);
    c.name=QFileInfo(path).completeBaseName();
    auto& f=c.shape;f.length=p.length;f.width=p.width;f.height=p.thickness;
    if(f.kind==Kind::Plate){f.fillet=p.fillet;f.count=p.holes;f.diameter=p.diameter;f.pitch=p.pitch;}
    else f.bore=p.holes?p.diameter:0;
    return c;
}
QJsonArray cutRows(const Feature& feature){
    QJsonArray rows;
    for(const auto& cut:feature.cuts){
        QJsonObject row{{"key",QString::fromStdString(cut.key)},
            {"kind",QStringList{"Hole","Pocket","Slot"}.at(int(cut.kind))},
            {"x",cut.x},{"y",cut.y},{"width",cut.width},{"depth",cut.depth},{"suppressed",cut.suppressed}};
        if(cut.kind!=CutKind::Hole){row["length"]=cut.length;row["angle"]=cut.angle;}
        rows.append(row);
    }
    return rows;
}
QJsonArray parameterRows(const Assembly& a){
    QJsonArray rows;
    for(const auto& p:a.parameters){
        QJsonObject row{{"name",p.name},{"value",p.value}};
        if(!p.expression.isEmpty())row["expression"]=p.expression;
        rows.append(row);
    }
    return rows;
}
QJsonArray bindingRows(const Component& c){
    QJsonArray rows;
    for(const auto& link:c.bindings)
        rows.append(QJsonObject{{"field",link.field},{"expression",link.expression}});
    return rows;
}
Assembly loadAssembly(const QString& path){
    auto obj=QJsonDocument::fromJson(readLimited(path,maxFile)).object();
    const bool folded=obj["schema"]=="zirex.assembly/4";
    const bool advanced=folded||obj["schema"]=="zirex.assembly/3";
    const bool linked=advanced||obj["schema"]=="zirex.assembly/2";
    check(linked||obj["schema"]=="zirex.assembly/1","Expected a Zerix assembly v1 through v4.");
    check(linked?obj["parameters"].isArray():!obj.contains("parameters"),"Linked dimensions require assembly v2 or later.");
    auto rows=obj["parts"].toArray();
    check(rows.size()>=1&&rows.size()<=maxParts,"Expected 1 to 96 components.");
    Assembly a;a.title=cleanName(obj["title"].toString());
    auto parameters=obj["parameters"].toArray();
    check(parameters.size()<=64,"Use at most 64 parameters.");
    for(const auto& item:parameters){
        const auto row=item.toObject();
        check(row["name"].isString()&&(!row.contains("expression")||row["expression"].isString()),
              "Invalid parameter definition.");
        a.parameters.push_back({row["name"].toString(),number(row["value"]),row["expression"].toString()});
    }
    for(auto item:rows){
        auto row=item.toObject();
        const auto shape=row["shape"].toObject();
        check(folded||shape["kind"]!="Sheet","Sheet stock requires assembly v4.");
        check(advanced||!shape.contains("cuts"),"Cut history requires assembly v3.");
        Component c;c.name=cleanName(row["name"].toString());c.shape=shapeFrom(shape);
        if(row.contains("bindings")){
            check(linked&&row["bindings"].isArray()&&row["bindings"].toArray().size()<=(advanced?64:20),
                  "Use a bindings array within this assembly version’s limits.");
            for(auto entry:row["bindings"].toArray()){
                const auto link=entry.toObject();
                auto field=link["field"].toString();
                const bool special=field.startsWith("constraint.")||field.startsWith("cut.");
                check((special?advanced:shape[field].isDouble())&&link["expression"].isString(),
                      "Each bound field needs a dimension and a formula. Sketch links and cuts require v3.");
                c.bindings.push_back({field,link["expression"].toString()});
            }
        }
        if(hasLinkedConstraints(c)){
            // shapeFrom solves the input profile. A linked file must already
            // contain that solution, so review cannot silently change its shape.
            const auto vertices=shape["points"].toArray();
            for(size_t i=0;i<c.shape.points.size();++i){
                auto p=vertices.at(int(i)).toArray();
                const auto& v=c.shape.points[i];
                check(std::hypot(p[0].toDouble()-v.x,p[1].toDouble()-v.y)<1.e-7,
                      "Saved sketch points are inconsistent with the linked constraints.");
            }
        }
        c.offset=vectorFrom(row["offset"]);c.angles=vectorFrom(row["angles"]);
        c.parent=integer(row["parent"]);c.mate=integer(row["mate"]);c.hole=integer(row["hole"]);
        if(c.mate>=3){
            if(row.contains("target"))c.target=row["target"].toString();
            if(row.contains("source"))c.source=row["source"].toString();
            if(row.contains("sourceHole"))c.sourceHole=integer(row["sourceHole"]);
            if(c.mate>=4){
                c.axis=row["axis"].toString();
                c.travel=number(row["travel"]);c.lower=number(row["lower"]);c.upper=number(row["upper"]);
            }
        }
        c.density=number(row["density"]);
        auto color=row["rgb"].toString();bool ok=false;c.rgb=color.toUInt(&ok,16);
        check(ok&&color.size()==6&&QString::number(c.rgb,16).rightJustified(6,QChar(48))==color.toLower(),"Invalid component color.");
        if(c.shape.kind==Kind::Step)
            c.step=QByteArray::fromBase64(row["step"].toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
        validateComponent(c,int(a.parts.size()));a.parts.push_back(std::move(c));
    }
    // Reject stale values rather than opening a different solid from the one
    // stored in a proposal. Explicit configuration recomputes both caches.
    validateParameters(a);
    return a;
}
void saveAssembly(const Assembly& a,const QString& path){
    validateParameters(a);
    bool linked=!a.parameters.empty(),advanced=false,folded=false;
    QJsonArray rows;
    check(!a.parts.empty()&&a.parts.size()<=maxParts,"Expected 1 to 96 components.");
    for(const auto& c:a.parts){
        validateComponent(c,int(rows.size()));
        folded=folded||c.shape.kind==Kind::Sheet;
        advanced=advanced||!c.shape.cuts.empty()||hasLinkedConstraints(c)||c.bindings.size()>20;
        QJsonObject row{{"name",c.name},{"shape",shapeValue(c.shape)},{"offset",vectorValue(c.offset)},
            {"angles",vectorValue(c.angles)},{"parent",c.parent},{"mate",c.mate},{"hole",c.hole},
            {"rgb",QString("%1").arg(c.rgb,6,16,QChar('0'))},{"density",c.density}};
        addJointFields(row,c);
        if(!c.bindings.empty()){row["bindings"]=bindingRows(c);linked=true;}
        if(c.shape.kind==Kind::Step)row["step"]=QString::fromLatin1(c.step.toBase64());
        rows.append(row);
    }
    // A v1 reader must fail closed instead of silently detaching formulas.
    QJsonObject doc{{"schema",folded?"zirex.assembly/4":advanced?"zirex.assembly/3":linked?"zirex.assembly/2":"zirex.assembly/1"},
                    {"title",cleanName(a.title)},{"parts",rows}};
    if(linked||advanced||folded)doc["parameters"]=parameterRows(a);
    auto data=QJsonDocument(doc).toJson();
    check(data.size()<=maxFile,"Assembly file exceeds 64 MiB.");
    saveBytes(path,data);
}
Build rebuild(const Assembly& a,const Build* previous){
    validateParameters(a);
    check(!a.parts.empty()&&a.parts.size()<=maxParts,"Expected 1 to 96 components.");
    Build b;
    std::size_t tris=0;
    for(int i=0;i<int(a.parts.size());++i){
        auto& c=a.parts[i];
        try{
            validateComponent(c,i);
            const auto key=keyFor(c);
            auto lookup=[&](const Build& ref)->Body{
                auto it=std::find(ref.keys.begin(),ref.keys.end(),key);
                return it==ref.keys.end()?Body{}:ref.local.at(it-ref.keys.begin());
            };
            auto local=lookup(b);
            if(!local&&previous)local=lookup(*previous);
            if(!local)local=std::make_shared<Geometry>(localBody(c));
            tris+=local->triangles.size();check(tris<=1000000,"Assembly exceeds one million triangles.");
            Vec offset=c.offset;
            Pose p;
            if(c.parent>=0){
                p=b.poses.at(c.parent);
                auto& f=a.parts[c.parent].shape;
                if(c.mate==1)offset.z+=b.local[c.parent]->high.z;
                if(c.mate==2){
                    check(f.kind==Kind::Flange&&c.hole<f.count,"Choose an existing flange hole.");
                    double theta=2*std::numbers::pi*c.hole/f.count;
                    offset.x+=0.5*f.pitch*std::cos(theta);
                    offset.y+=0.5*f.pitch*std::sin(theta);
                }
            }
            auto pose=c.mate<3?relative(p,offset,c.angles):
                attachedPose(c,*local,a.parts.at(c.parent),*b.local.at(c.parent),p);
            b.poses.push_back(pose);
            b.keys.push_back(key);b.local.push_back(local);
            // Motion studies frequently move a small subassembly. Reuse an
            // immutable world solid only at the identical pose and local body.
            auto unchanged=[&]{
                if(!previous||i>=int(previous->poses.size())||previous->local.at(i)!=local)return false;
                const auto& old=previous->poses[i];
                return old.origin.x==pose.origin.x&&old.origin.y==pose.origin.y&&
                       old.origin.z==pose.origin.z&&old.rotation==pose.rotation;
            };
            b.world.push_back(unchanged()?previous->world.at(i):std::make_shared<Geometry>(placed(*local,pose)));
            b.mass+=local->volume*c.density/1000.;
        }catch(const std::exception& e){throw std::runtime_error((QString("#%1 %2 • ").arg(i+1).arg(c.name)+QString::fromUtf8(e.what())).toStdString());}
    }
    return b;
}
Geometry merged(const Build& b){
    std::vector<const Geometry*> list;
    for(auto& g:b.world)list.push_back(g.get());
    return compound(list);
}
std::vector<Geometry> exploded(const Build& b,double mm){
    std::vector<Geometry> result;
    for(auto& g:b.world){
        Pose shift;
        double height=(g->low.z+g->high.z)*.5;
        auto& base=*b.world[0];
        double z=(base.low.z+base.high.z)*.5;
        shift.origin.z=mm*(height-z)/std::max(5.,base.high.z-base.low.z);
        result.push_back(placed(*g,shift));
    }
    return result;
}
QJsonObject assemblyStats(const Assembly& a,const Build& b){
    auto g=merged(b);
    QJsonArray parts;
    for(size_t i=0;i<a.parts.size();++i){
        const auto& c=a.parts[i];const auto& w=*b.world[i];
        QJsonObject row{{"id",int(i+1)},{"name",c.name},{"type",kinds().value(int(c.shape.kind))},
            {"volumeMm3",w.volume},{"massG",w.volume*c.density/1000.},{"originMm",vectorValue(b.poses[i].origin)},
            {"lowMm",vectorValue(w.low)},{"highMm",vectorValue(w.high)}};
        row["parentId"]=c.parent+1;row["mate"]=c.mate;row["hole"]=c.hole;
        addJointFields(row,c);
        if(!c.bindings.empty())row["bindings"]=bindingRows(c);
        if(!c.shape.cuts.empty())row["cuts"]=cutRows(c.shape);
        if(c.shape.kind==Kind::Sheet)row["sheet"]=sheetReport(c);
        if(c.shape.kind==Kind::Loft)row["loft"]=shapeValue(c.shape);
        if(isProfile(c.shape.kind)){
            auto solution=solveSketch(c.shape.points,c.shape.constraints);
            row["dof"]=solution.dof;row["redundant"]=solution.redundant;
            row["constraintCount"]=int(c.shape.constraints.size());
            row["constraints"]=writeConstraints(c.shape);
            row["points"]=shapeValue(c.shape)["points"];
            if(c.shape.kind==Kind::Lathe)row["sweep"]=c.shape.sweep;
        }
        parts.append(row);
    }
    return {{"title",a.title},{"parts",parts},{"parameters",parameterRows(a)},{"solids",g.solids},{"faces",g.faces},{"volumeSumMm3",g.volume},
        {"massG",b.mass},{"sizeMm",vectorValue({g.high.x-g.low.x,g.high.y-g.low.y,g.high.z-g.low.z})}};
}
void outputAssembly(const Assembly& a,const Build& b,const QString& path){
    auto ext=QFileInfo(path).suffix().toLower();
    if(ext=="zasm"){saveAssembly(a,path);return;}
    std::vector<SceneMesh> meshes;
    std::vector<SheetPart> sheet;
    QByteArray csv="\xef\xbb\xbfItem,Name,Type,Parent ID,Density g/cm3,Volume mm3,Mass g,X mm,Y mm,Z mm\r\n";
    for(size_t i=0;i<a.parts.size();++i){
        auto& c=a.parts[i];auto& g=b.world[i];auto pos=b.poses[i].origin;
        meshes.push_back({g.get(),c.name,c.rgb});
        sheet.push_back({g.get(),c.name,c.rgb});
        QStringList row{QString::number(i+1),csvCell(c.name),kinds().value(int(c.shape.kind)),QString::number(c.parent+1)};
        for(auto n:{c.density,g->volume,g->volume*c.density/1000.,pos.x,pos.y,pos.z})row<<QString::number(n,'f',5);
        csv+=row.join(',').toUtf8()+"\r\n";
    }
    if(ext=="csv")saveBytes(path,csv);
    else if(ext=="glb")writeSceneGlb(meshes,nativePath(path));
    else if(ext=="3mf")writeScene3mf(meshes,nativePath(path));
    else if(ext=="svg")writeAssemblySheet(sheet,a.title,nativePath(path));
    else if(ext=="step"||ext=="stp"||ext=="stl")exportFile(path,merged(b));
    else throw std::runtime_error("Choose .zasm, .step, .stl, .glb, .3mf, .svg or .csv output.");
}
QString pairState(Contact c){
    return c.volume>1e-7?"Interference":c.distance<=1e-6?"Contact":"Clearance";
}
QJsonObject assemblyCli(const QStringList& args){
    auto op=args.value(0);
    auto dest=[](const QString& path){
        check(!QFileInfo::exists(path)&&!QFileInfo(path).isSymLink(),"Choose a new output file.");
        return path;
    };
    if(op=="audit")return auditCli(args);
    if(op=="guard")return guardCli(args);
    if(op=="sweep")return sweepCli(args);
    if(op=="sequence")return sequenceCli(args);
    if(op=="sample"&&args.size()==3){
        static const QMap<QString,Assembly(*)()> demos{
            {"drive",driveDemo},{"flange",flangeDemo},{"bearing",bearingDemo},
            {"bracket",bracketDemo},{"stage",stageDemo},{"duct",ductDemo},{"parameters",parametersDemo},{"machining",machiningDemo},{"sheet",sheetDemo},{"robot",robotDemo},{"fixture",fixtureDemo},{"dash",dashDemo},{"shuttle",shuttleDemo},{"mold",draftDemo},{"housing",housingDemo}};
        auto sample=demos.value(args[1]);
        check(sample,"Choose a sample from "+demos.keys().join(", ")+".");
        auto a=sample();
        auto b=rebuild(a);
        outputAssembly(a,b,dest(args[2]));return assemblyStats(a,b);
    }
    if((op=="section"||op=="sections")&&(args.size()==5||args.size()==6)){
        auto model=sectionSource(args[1]);
        auto geometry=rebuild(model);
        const auto axis=args[2];
        bool ok=false;
        int id=args[4].toInt(&ok);
        check(ok&&id>=0&&id<=int(model.parts.size()),"Choose a component number or 0 for all.");
        QString path;
        if(args.size()==6)path=dest(args[5]);
        QJsonObject answer;
        if(op=="section"){
            double offset=args[3].toDouble(&ok);
            check(ok&&std::isfinite(offset),"A finite section coordinate is required.");
            auto s=sectionAt(model,geometry,axis,offset,id);
            answer=sectionJson(s);
            auto [low,high]=sectionRange(geometry,axis,id);
            answer["rangeMm"]=QJsonArray{low,high};
            if(args.size()==6)exportSection(s,path);
        }else{
            int count=args[3].toInt(&ok);
            check(ok,"A whole number of samples is required.");
            answer=sectionStudy(model,geometry,axis,id,count);
            if(args.size()==6)exportSectionStudy(answer,path);
        }
        if(args.size()==6)answer["output"]=path;
        return answer;
    }
    check(args.size()>=2,"Choose a .zasm file.");
    auto a=loadAssembly(args[1]);
    auto index=[&](const QString& v){bool ok=false;int id=v.toInt(&ok);
        check(ok&&id>=1&&id<=int(a.parts.size()),"Unknown component number.");return id-1;};
    auto scalar=[](const QString& v){bool ok=false;auto n=v.toDouble(&ok);
        check(ok&&std::isfinite(n),"A finite number is required.");return n;};
    if(op=="configure"&&args.size()>=5&&args.size()%2==1){
        const auto path=dest(args.last());
        check(QFileInfo(path).suffix().toLower()=="zasm","Use .zasm for a revised assembly.");
        QStringList changed;
        for(int i=2;i+1<args.size()-1;i+=2){
            auto it=std::find_if(a.parameters.begin(),a.parameters.end(),[&](const auto& p){return p.name==args[i];});
            check(it!=a.parameters.end()&&it->expression.isEmpty(),"Choose an independent parameter.");
            check(!changed.contains(it->name),"Specify each input once.");
            changed.append(it->name);
            it->value=scalar(args[i+1]);
        }
        updateParameters(a);
        auto reply=assemblyStats(a,rebuild(a));reply["output"]=path;
        saveAssembly(a,path);
        return reply;
    }
    if(op=="joint"&&args.size()==5){
        auto path=dest(args[4]);
        check(QFileInfo(path).suffix().toLower()=="zasm","Use .zasm for joint positions.");
        auto& joint=a.parts[index(args[2])];
        check(joint.mate==4||joint.mate==5,"Choose a hinge or slider.");
        joint.travel=scalar(args[3]);
        auto state=rebuild(a);
        auto reply=assemblyStats(a,state);reply["output"]=path;
        saveAssembly(a,path);return reply;
    }
    if(op=="dimension"&&args.size()==6){
        const auto path=dest(args[5]);
        check(QFileInfo(path).suffix().toLower()=="zasm","Use .zasm for a revised assembly.");
        bool ok=false;const int rule=args[3].toInt(&ok);
        check(ok&&rule>0,"Use a positive dimension number.");
        auto& component=a.parts[index(args[2])];
        for(const auto& binding:component.bindings)
            check(binding.field!="constraint."+QString::number(rule),"This constraint is linked. Use configure or unlink it first.");
        driveDimension(component.shape,rule-1,scalar(args[4]));
        auto updated=rebuild(a);
        auto reply=assemblyStats(a,updated);reply["output"]=path;
        saveAssembly(a,path);
        return reply;
    }
    auto b=rebuild(a);
    if(op=="mass"&&args.size()==2)return massProperties(a,b);
    if(op=="study"&&args.size()==6){
        bool ok=false;int count=args[5].toInt(&ok);
        check(ok,"Choose a whole number of samples.");
        return travelStudy(a,b,index(args[2]),index(args[3]),index(args[4]),count);
    }
    if(op=="scan"&&(args.size()==2||args.size()==3))
        return scanAssembly(a,b,args.size()==3?scalar(args[2]):.2);
    if(op=="motion"&&args.size()==6){
        const int joint=index(args[2]);
        const double seconds=scalar(args[3]);
        check(seconds>=.1&&seconds<=120,"Choose a total clip duration between 0.1 and 120 seconds.");
        check(args[4]=="once"||args[4]=="loop","Use once or loop for the joint path.");
        const auto path=dest(args[5]);
        check(QFileInfo(path).suffix().toLower()=="glb","Use a .glb motion file.");
        const auto& c=a.parts.at(joint);
        check(c.mate==4||c.mate==5,"Select a hinge or slider joint.");
        QJsonArray animated;
        int triangles=0;
        for(int i=0;i<int(a.parts.size());++i){
            triangles+=int(b.world[i]->triangles.size());
            int ancestor=i;
            while(ancestor>joint)ancestor=a.parts[ancestor].parent;
            if(ancestor==joint)animated.append(i+1);
        }
        writeMotionGlb(a,b,joint,seconds,args[4]=="loop",nativePath(path));
        return {{"output",path},{"mimeType","model/gltf-binary"},{"joint",joint+1},
                {"type",c.mate==4?"Hinge":"Slider"},{"axis",c.axis},{"mode",args[4]},
                {"durationSeconds",seconds},{"start",c.lower},{"limit",c.upper},
                {"unit",c.mate==4?"deg":"mm"},{"animatedIds",animated},{"triangles",triangles},
                {"meshCount",int(a.parts.size())},{"bytes",QFileInfo(path).size()}};
    }
    if(op=="calibrate"&&args.size()==4){
        const auto& c=a.parts[index(args[2])];
        auto calibrated=c;
        const double measured=scalar(args[3]);
        calibrated.shape.kFactor=calibratedK(c.shape,measured);
        auto report=sheetReport(calibrated);
        report["previousKFactor"]=c.shape.kFactor;
        report["measuredBlankMm"]=measured;
        report["previousFlatLengthMm"]=sheetPlan(c.shape).flatLength;
        return report;
    }
    if(op=="unfold"&&(args.size()==3||args.size()==4)){
        const auto& c=a.parts[index(args[2])];
        auto report=sheetReport(c);
        if(args.size()==4){
            exportSheet(c,dest(args[3]));
            report["output"]=args[3];
        }
        return report;
    }
    if(op=="layout"&&args.size()==4){
        const auto& c=a.parts[index(args[2])];
        writeCutLayout(c,dest(args[3]));
        const auto count=std::count_if(c.shape.cuts.begin(),c.shape.cuts.end(),[](const auto& cut){return !cut.suppressed;});
        return {{"activeCuts",int(count)},{"unit","mm"},{"frame","local XY"},{"output",args[3]}};
    }
    if(op=="profile"&&args.size()==5){
        const auto& f=a.parts[index(args[2])].shape;
        check(isProfile(f.kind),"Choose a Sketch or Lathe component.");
        int loops=exportProfileDxf(f.points,scalar(args[3]),dest(args[4]));
        return {{"loops",loops},{"output",args[4]}};
    }
    if(op=="inspect"&&args.size()==2)return assemblyStats(a,b);
    if(op=="convert"&&args.size()==3){
        outputAssembly(a,b,dest(args[2]));return {{"output",args[2]},{"parts",int(a.parts.size())}};
    }
    if((op=="pair"&&args.size()==4)||(op=="boolean"&&args.size()==6)){
        int i=index(args[2]),j=index(args[3]);check(i!=j,"Choose two different components.");
        if(op=="pair"){
            auto c=inspectPair(*b.world[i],*b.world[j]);
            return {{"state",pairState(c)},{"overlapMm3",c.volume},{"gapMm",c.distance}};
        }
        auto g=booleanResult(*b.world[i],*b.world[j],args[4].toStdString());
        exportFile(dest(args[5]),g);
        return {{"output",args[5]},{"volumeMm3",g.volume},{"solids",g.solids}};
    }
    throw std::runtime_error("assembly sample drive|flange|bearing|bracket|stage|duct|parameters|machining|sheet|robot|fixture|dash|shuttle|mold|housing OUT | audit FILE CLIP SCOPE MM MS PAIR_BUDGET BUDGET [OUT.json] | guard FILE CLIP A B MM MS BUDGET [OUT.json] | sequence FILE CLIP | sweep FILE CLIP SAMPLES MM [OUT] | configure FILE NAME VALUE [NAME VALUE ...] OUT.zasm | section FILE X|Y|Z OFFSET_MM ID [OUT] | sections FILE X|Y|Z COUNT ID [OUT] | layout FILE ID OUT.dxf | joint FILE ID VALUE OUT.zasm | study FILE JOINT MOVING FIXED SAMPLES | mass FILE | scan FILE [MM] | profile FILE A MM OUT.dxf | dimension FILE A RULE VALUE OUT.zasm | inspect FILE | pair FILE A B | convert FILE OUT | boolean FILE A B cut|fuse|common OUT");
}
}
