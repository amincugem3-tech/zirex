#include "Audit.h"
#include "Assembly.h"
#include "Sequence.h"
#include "Sweep.h"
#include "Guard.h"

namespace zx {
namespace {
Component plate(QString name,double x,double y,double z,double fillet,unsigned rgb) {
    auto part=preset(Kind::Plate);part.name=name;part.rgb=rgb;
    auto& p=part.shape;
    p.length=x;p.width=y;p.height=z;p.fillet=fillet;
    return part;
}
void attach(Component& part,int parent,QString target="Top",QString source="Bottom"){
    part.mate=3;part.parent=parent;part.target=target;part.source=source;
}
}
Assembly stageDemo(){
    Assembly a;a.title="Linear stage";
    auto& p=a.parts;
    auto base=plate("Machine bed",180,88,10,7,0x285574);
    base.shape.count=5;base.shape.diameter=9;base.shape.pitch=37;
    p.push_back(base);
    for(int dir:{-1,1}){
        auto rail=plate(dir<0?"Front rail":"Rear rail",150,9,8,1,0x96aebb);
        attach(rail,0);rail.offset.y=dir*24.;rail.density=7.85;p.push_back(rail);
    }
    for(int dir:{-1,1}){
        auto stop=plate(dir<0?"Left stop":"Right stop",10,70,18,0,0x396982);
        attach(stop,0);stop.offset.x=dir*81.;p.push_back(stop);
    }
    auto slider=plate("Carriage",48,70,10,3,0xdc8932);
    attach(slider,1);slider.offset={-48,24,0};
    slider.mate=5;slider.axis="X";slider.lower=0;slider.upper=110;slider.travel=28;p.push_back(slider);
    auto spacer=preset(Kind::Cylinder);spacer.name="Pivot seat";spacer.rgb=0x7891a4;
    spacer.shape.length=26;spacer.shape.height=5;spacer.shape.bore=8.2;
    attach(spacer,5);spacer.offset.y=-10;p.push_back(spacer);
    auto arm=plate("Pivot arm",73,20,8,8,0x267d89);
    arm.shape.pitch=50;arm.shape.count=2;arm.shape.diameter=8.2;
    attach(arm,6,"Top","Hole");arm.mate=4;arm.axis="Z";arm.lower=-40;arm.upper=130;
    arm.travel=42;p.push_back(arm);
    auto pivot=preset(Kind::Bolt);pivot.name="Pivot bolt";pivot.shape.height=13;
    attach(pivot,7,"HoleTop","Shoulder");p.push_back(pivot);
    auto knob=preset(Kind::Lathe);knob.name="Turned grip";knob.rgb=0x244361;
    knob.shape.points={{4.1,0},{8,0},{8,4},{7,5},{7,15},{9,17},{9,21},{8,22},{4.1,22}};
    attach(knob,7,"HoleTop","Origin");knob.hole=1;p.push_back(knob);
    auto pin=preset(Kind::Bolt);pin.name="Grip bolt";pin.shape.height=30;
    attach(pin,9,"Top","Shoulder");p.push_back(pin);
    for(int stop:{3,4})for(int sign:{-1,1}){
        auto pad=preset(Kind::Cylinder);pad.name="Stop pad";pad.shape.length=7;pad.shape.bore=0;
        pad.shape.height=2;pad.rgb=0x182e3f;attach(pad,stop);pad.offset.y=sign*24.;p.push_back(pad);
    }
    return a;
}
Assembly ductDemo(){
    Assembly a;a.title="Transition duct";
    auto inlet=preset(Kind::Flange);inlet.name="Inlet flange";inlet.rgb=0x294e6c;
    auto& base=inlet.shape;base.length=108;base.bore=62;base.pitch=90;base.diameter=8.5;
    base.count=8;base.rise=0;base.height=9;
    a.parts.push_back(inlet);
    auto duct=preset(Kind::Loft);duct.name="Twisted duct";duct.rgb=0xce8540;
    auto& f=duct.shape;f.length=70;f.width=70;f.height=76;f.midX=68;f.midY=36;
    f.endX=54;f.endY=54;f.shiftX=32;f.shiftY=5;f.twist=52;f.wall=4;
    attach(duct,0,"Top","Inlet");a.parts.push_back(duct);
    auto exit=inlet;exit.name="Outlet flange";exit.rgb=0x346381;
    exit.shape.length=92;exit.shape.pitch=74;exit.shape.bore=46;exit.shape.count=6;
    attach(exit,1,"Outlet","Bottom");a.parts.push_back(exit);
    for(int flange:{0,2}){
        int count=a.parts[flange].shape.count;
        for(int i=0;i<count;++i){
            auto bolt=preset(Kind::Bolt);bolt.name=flange?"Outlet bolt":"Inlet bolt";
            bolt.shape.height=9;bolt.angles.z=i*360./count;bolt.rgb=0xb3cad5;
            attach(bolt,flange,"HoleTop","Shoulder");bolt.hole=i;a.parts.push_back(bolt);
        }
    }
    return a;
}

Assembly robotDemo(){
    Assembly a;a.title="SCARA robot";
    auto& p=a.parts;
    constexpr unsigned ink=0x203950,metal=0xaac0d0,alloy=0xe1e9ed,orange=0xf2872f,teal=0x198b8e;
    auto cylinder=[&](QString name,int parent,double diameter,double height,unsigned color,double bore=0.){
        auto part=preset(Kind::Cylinder);part.name=name;part.rgb=color;
        part.shape.length=diameter;part.shape.height=height;part.shape.bore=bore;
        attach(part,parent);
        return part;
    };
    auto base=plate("Foot plate",86,84,12,10,ink);
    base.shape.count=2;base.shape.diameter=7;base.shape.pitch=72;p.push_back(base);
    p.push_back(cylinder("Pedestal",0,55,60,alloy));
    p.push_back(cylinder("Drive collar",1,58,7,orange));
    p.push_back(cylinder("Shoulder drive",2,45,15,ink));
    auto link=plate("Shoulder link",140,40,16,19,alloy);
    link.shape.count=2;link.shape.pitch=100;link.shape.diameter=18;
    attach(link,3,"Top","Hole");link.mate=4;link.axis="Z";link.lower=-90;link.upper=90;link.travel=-45;
    p.push_back(link);
    auto cap=cylinder("Shoulder cover",4,32,5,teal);cap.target="HoleTop";p.push_back(cap);
    auto seat=cylinder("Elbow collar",4,38,5,orange);seat.target="HoleTop";seat.hole=1;p.push_back(seat);
    p.push_back(cylinder("Elbow drive",6,32,14,ink));
    auto forearm=plate("Elbow link",119,34,14,16,alloy);
    forearm.shape.count=2;forearm.shape.pitch=85;forearm.shape.diameter=16;
    attach(forearm,7,"Top","Hole");forearm.mate=4;forearm.axis="Z";forearm.lower=-130;forearm.upper=130;forearm.travel=60;
    p.push_back(forearm);
    auto cover=cylinder("Elbow cover",8,28,5,teal);cover.target="HoleTop";p.push_back(cover);
    auto sleeve=cylinder("Spindle guide",8,29,17,ink,16);sleeve.target="HoleTop";sleeve.hole=1;p.push_back(sleeve);
    auto bushing=cylinder("Lower bushing",8,28,9,orange,16);
    attach(bushing,8,"Hole","Top");bushing.hole=1;p.push_back(bushing);
    auto spindle=cylinder("Sliding spindle",8,14,120,metal);
    spindle.target="Hole";spindle.hole=1;spindle.offset.z=-45;spindle.mate=5;
    spindle.axis="Z";spindle.lower=-35;spindle.upper=0;spindle.travel=-35;p.push_back(spindle);
    auto wrist=plate("Rotary wrist",40,18,10,4,ink);
    attach(wrist,12,"Bottom","Top");wrist.mate=4;wrist.axis="Z";wrist.lower=-180;wrist.upper=180;
    wrist.travel=-15;p.push_back(wrist);
    for(int dir:{-1,1}){
        auto jaw=plate(dir<0?"Left jaw":"Right jaw",7,16,20,2,orange);
        attach(jaw,13,"Bottom","Top");jaw.offset.x=16*dir;p.push_back(jaw);
    }
    return a;
}

Assembly dashDemo(){
    Assembly a;a.title="Dash fixture";
    auto guide=plate("Guide base",80,32,4,2,0x385776);
    auto slide=plate("Slider",4,16,10,0,0x00a693);
    auto stop=plate("Stop",2,8,14,0,0xeb7235);
    for(auto* c:{&guide,&slide,&stop})c->shape.count=0;
    attach(slide,0,"Origin","Origin");
    slide.offset={-30,0,5};slide.axis="X";slide.mate=5;slide.upper=60;
    stop.parent=0;stop.offset={5,0,4};stop.density=7.85;
    a.parts={guide,slide,stop};
    return a;
}
Assembly shuttleDemo(){
    auto a=dashDemo();
    a.title="Twin shuttle";
    a.parts[0].name="Base";a.parts[0].shape.width=56;
    a.parts[1].name="Slider A";a.parts[1].offset.y=-14;
    a.parts[2].name="Stop A";a.parts[2].offset.y=-14;
    auto slide=a.parts[1],stop=a.parts[2];
    slide.name="Slider B";slide.offset.y=14;slide.travel=60;slide.rgb=0x2674c4;
    stop.name="Stop B";stop.offset={-5,14,4};
    auto rail=plate("Rail",76,4,8,1,0x899eb4);
    rail.parent=0;rail.offset.z=4;rail.shape.count=0;
    a.parts.insert(a.parts.end(),{slide,stop,rail});
    return a;
}
Sequence shuttleMotion(){
    return {1.2,{{1,{{0,0},{.57,0},{.63,60},{1.2,60}}},
                 {3,{{0,60},{.27,60},{.33,0},{1.2,0}}}}};
}
Assembly fixtureDemo(){
    auto a=robotDemo();
    a.title="SCARA fixture";
    a.parameters={{"divider",51,{}}};
    auto base=plate("Fixture bed",152,162,9,10,0x354f67);
    base.offset.x=169;a.parts.push_back(base);
    for(int dir:{-1,1}){
        auto pad=plate(dir<0?"Load pad":"Unload pad",84,50,8,7,0x468d91);
        attach(pad,16);pad.offset={-16,dir*49.,0};a.parts.push_back(pad);
    }
    auto wall=plate("Transfer divider",80,12,51,2,0xdf6740);
    attach(wall,16);wall.offset.x=16;wall.bindings={{"height","divider"}};
    a.parts.push_back(wall);
    return a;
}
}
