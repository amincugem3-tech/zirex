#include "CutLayout.h"
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace zx {
namespace {
QByteArray decimal(double value){
    if(!std::isfinite(value))throw std::runtime_error("Invalid DXF dimension.");
    if(value==0)return "0";
    // Shortest round-trip decimal, including for depth labels. Never use a
    // localized decimal separator or exponent notation in the layer name.
    char buffer[384];
    auto end=std::to_chars(buffer,buffer+sizeof buffer,value,std::chars_format::fixed);
    if(end.ec!=std::errc{})throw std::runtime_error("DXF coordinate out of range.");
    return {buffer,end.ptr-buffer};
}

double degrees(double value){
    const auto angle=std::fmod(value,360.);
    return angle<0?angle+360.:angle;
}

struct Drawing {
    struct Layer {QByteArray name;int color;};
    std::vector<Layer> layers{{"0",7}};
    QByteArray data;
    int next=32;
    Vec low,high;
    bool empty=true;

    void extend(Vec p){
        if(empty){low=high=p;empty=false;}
        low.x=std::min(low.x,p.x);low.y=std::min(low.y,p.y);
        high.x=std::max(high.x,p.x);high.y=std::max(high.y,p.y);
    }
    void tag(int code,const QByteArray& value){
        data+=QByteArray::number(code)+"\r\n"+value+"\r\n";
    }
    void handle(){tag(5,QByteArray::number(next++,16).toUpper());}
    void point(Vec p,int index=0){
        tag(10+index,decimal(p.x));tag(20+index,decimal(p.y));tag(30+index,"0");
    }
    void entity(const char* type){
        tag(0,type);handle();tag(100,"AcDbEntity");tag(8,layers.back().name);
    }
    void line(Vec a,Vec b){
        extend(a);extend(b);
        entity("LINE");tag(100,"AcDbLine");point(a);point(b,1);
    }
    void round(Vec center,double radius,double start=0,double sweep=360){
        // Complete end discs give the exact combined extents for a slot
        // and lie inside the blank for a rounded plate corner.
        extend({center.x-radius,center.y-radius});extend({center.x+radius,center.y+radius});
        entity(sweep==360?"CIRCLE":"ARC");tag(100,"AcDbCircle");
        point(center);tag(40,decimal(radius));
        if(sweep!=360){
            tag(100,"AcDbArc");tag(50,decimal(degrees(start)));tag(51,decimal(degrees(start+sweep)));
        }
    }

    void stock(const Feature& f){
        layers.push_back({"STOCK",7});
        if(f.kind==Kind::Sketch){
            if(f.points.size()<3||f.points.size()>256)throw std::runtime_error("Choose a closed sketch.");
            for(size_t i=0;i<f.points.size();++i)line(f.points[i],f.points[(i+1)%f.points.size()]);
            return;
        }
        const double x=f.length/2,y=f.width/2,r=f.fillet;
        line({-x+r,-y},{x-r,-y});if(r)round({x-r,-y+r},r,270,90);
        line({x,-y+r},{x,y-r});if(r)round({x-r,y-r},r,0,90);
        line({x-r,y},{-x+r,y});if(r)round({-x+r,y-r},r,90,90);
        line({-x,y-r},{-x,-y+r});if(r)round({-x+r,-y+r},r,180,90);
        if(f.count){
            layers.push_back({"STOCK_HOLES",4});
            for(int i=0;i<f.count;++i)
                round({(i-(f.count-1)*.5)*f.pitch,0},f.diameter/2);
        }
    }

    void operation(int id,const CutFeature& c){
        const auto kind=c.kind==CutKind::Hole?"Hole":c.kind==CutKind::Pocket?"Pocket":"Slot";
        auto layer="OP"+QByteArray::number(id).rightJustified(2,'0')+"_"+kind+"_"+QByteArray::fromStdString(c.key);
        layer+=c.depth==0?QByteArray("_THRU"):"_D"+decimal(c.depth);
        layers.push_back({layer,c.depth==0?3:2});
        const double r=c.width/2;
        if(c.kind==CutKind::Hole){round({c.x,c.y},r);return;}
        const double angle=c.angle*std::numbers::pi_v<double>/180.;
        const double cs=std::cos(angle),sn=std::sin(angle);
        auto xy=[&](double x,double y){return Vec{c.x+x*cs-y*sn,c.y+x*sn+y*cs};};
        const bool slot=c.kind==CutKind::Slot;
        const double h=slot?(c.length-c.width)/2:c.length/2;
        line(xy(-h,-r),xy(h,-r));
        if(slot)round(xy(h,0),r,c.angle-90,180);
        else line(xy(h,-r),xy(h,r));
        line(xy(h,r),xy(-h,r));
        if(slot)round(xy(-h,0),r,c.angle+90,180);
        else line(xy(-h,r),xy(-h,-r));
    }

    QByteArray finish(){
        auto entities=std::exchange(data,QByteArray{});
        tag(0,"SECTION");tag(2,"HEADER");
        tag(9,"$ACADVER");tag(1,"AC1015");
        tag(9,"$INSUNITS");tag(70,"4");
        tag(9,"$MEASUREMENT");tag(70,"1");
        tag(9,"$EXTMIN");point(low);tag(9,"$EXTMAX");point(high);
        tag(0,"ENDSEC");
        tag(0,"SECTION");tag(2,"TABLES");
        tag(0,"TABLE");tag(2,"LAYER");tag(5,"10");tag(330,"0");
        tag(100,"AcDbSymbolTable");tag(70,QByteArray::number(int(layers.size())));
        for(const auto& layer:layers){
            tag(0,"LAYER");handle();tag(330,"10");
            tag(100,"AcDbSymbolTableRecord");tag(100,"AcDbLayerTableRecord");
            tag(2,layer.name);tag(70,"0");tag(62,QByteArray::number(layer.color));tag(6,"CONTINUOUS");
        }
        tag(0,"ENDTAB");tag(0,"ENDSEC");
        tag(0,"SECTION");tag(2,"ENTITIES");data+=entities;
        tag(0,"ENDSEC");tag(0,"EOF");
        return data;
    }
};
}

void writeCutLayout(const Component& part,const QString& path){
    const auto& f=part.shape;
    if(QFileInfo(path).suffix().toLower()!="dxf")throw std::runtime_error("Choose a .dxf file for cut layout.");
    if(f.kind!=Kind::Plate&&f.kind!=Kind::Sketch)
        throw std::runtime_error("Choose a plate or an extruded sketch for cut layout.");
    validateCuts(f.cuts);
    if(std::none_of(f.cuts.begin(),f.cuts.end(),[](const auto& c){return !c.suppressed;}))
        throw std::runtime_error("Cut layout requires at least one active machining feature.");
    Drawing drawing;
    drawing.stock(f);
    for(size_t i=0;i<f.cuts.size();++i)
        if(!f.cuts[i].suppressed)drawing.operation(int(i+1),f.cuts[i]);
    const auto bytes=drawing.finish();
    QSaveFile out(path);
    if(!out.open(QIODevice::WriteOnly)||out.write(bytes)!=bytes.size()||!out.commit())
        throw std::runtime_error("Could not save DXF cut layout. Check the destination folder.");
}
}
