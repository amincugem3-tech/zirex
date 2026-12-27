#include "Section.h"

#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace zx {
namespace {
void require(bool ok,const char* message){
    if(!ok)throw std::runtime_error(message);
}
void save(const QString& path,const char* extension,const QByteArray& data){
    require(QFileInfo(path).suffix().toLower()==extension,"Choose the correct file extension for this section export.");
    QSaveFile out(path);
    require(out.open(QIODevice::WriteOnly)&&out.write(data)==data.size()&&out.commit(),
            "Could not save the section. Check the destination folder.");
}
QString number(double n,int digits=17){
    require(std::isfinite(n),"A section value is not finite.");
    return QString::number(n==0?0:n,'g',digits);
}
QString identifier(int id){return QString::number(id).rightJustified(2,'0');}
QString safeText(const QString& value){
    QString result;
    for(char32_t cp:value.toUcs4()){
        if(cp==0xfffe||cp==0xffff||QChar::category(cp)==QChar::Other_Control||
           QChar::category(cp)==QChar::Other_Format)result+=' ';
        else result+=QString::fromUcs4(&cp,1);
    }
    return result.simplified();
}
QString cell(QString value){
    value=safeText(value);
    if(!value.isEmpty()&&QString("=+-@＝＋－＠").contains(value[0]))value.prepend('\'');
    return '"'+value.replace("\"","\"\"")+'"';
}
double degrees(double angle){
    angle=std::fmod(angle,360.);
    return angle<0?angle+360.:angle;
}

struct Bounds {
    Vec lo,hi;
    bool sampled=false;
    void include(Vec p){
        require(std::isfinite(p.x)&&std::isfinite(p.y),"Invalid section point.");
        lo.x=std::min(lo.x,p.x);lo.y=std::min(lo.y,p.y);
        hi.x=std::max(hi.x,p.x);hi.y=std::max(hi.y,p.y);
    }
    explicit Bounds(const Section& s){
        require(!s.parts.empty(),"The plane has no section to draw.");
        lo.x=lo.y=std::numeric_limits<double>::infinity();hi.x=hi.y=-lo.x;
        for(const auto& part:s.parts)for(const auto& loop:part.loops)for(const auto& edge:loop.edges){
            require(edge.points.size()>=2,"Incomplete section edge.");
            for(auto p:edge.points)include(p);
            if(edge.type==SectionEdge::Polyline)sampled=true;
            if(edge.type!=SectionEdge::Arc&&edge.type!=SectionEdge::Circle)continue;
            // Do not miss cardinal extrema between the display samples.
            const auto first=edge.start+std::min(0.,edge.sweep);
            const auto r=edge.radius;
            require(r>0&&std::isfinite(r),"Invalid section radius.");
            const Vec extreme[]={{r,0},{0,r},{-r,0},{0,-r}};
            for(int i=0;i<4;i++)
                if(edge.type==SectionEdge::Circle||degrees(i*90.-first)<=std::abs(edge.sweep))
                    include({edge.center.x+extreme[i].x,edge.center.y+extreme[i].y});
        }
        require(hi.x>lo.x&&hi.y>lo.y,"The plane has no measurable region.");
    }
};

struct Dxf {
    QByteArray data;
    int next=32;
    void tag(int code,const QByteArray& value){data+=QByteArray::number(code)+"\r\n"+value+"\r\n";}
    void tag(int code,double value){tag(code,number(value).toLatin1());}
    void handle(){tag(5,QByteArray::number(next++,16).toUpper());}
    void point(Vec p,int i=0){tag(10+i,p.x);tag(20+i,p.y);tag(30+i,0.);}
    QByteArray layer(int id){return id?("PART_"+identifier(id)).toLatin1():QByteArray("0");}
    void define(int id){
        tag(0,"LAYER");handle();tag(330,"10");
        tag(100,"AcDbSymbolTableRecord");tag(100,"AcDbLayerTableRecord");
        tag(2,layer(id));tag(70,0.);tag(62,id?1+(id+2)%6:7);tag(6,"CONTINUOUS");
    }
    void edge(int id,const SectionEdge& e){
        auto start=[&](const char* type){
            tag(0,type);handle();tag(100,"AcDbEntity");tag(8,layer(id));
        };
        if(e.type==SectionEdge::Line){
            start("LINE");tag(100,"AcDbLine");
            point(e.points.front());point(e.points.back(),1);
        }else if(e.type==SectionEdge::Polyline){
            const auto& pts=e.points;
            auto p=pts.front(),q=pts.back();
            const bool closed=pts.size()>3&&std::hypot(p.x-q.x,p.y-q.y)<1.e-9;
            start("LWPOLYLINE");tag(100,"AcDbPolyline");
            tag(90,pts.size()-closed);tag(70,closed?1.:0.);
            for(size_t i=0;i<pts.size()-closed;i++){tag(10,pts[i].x);tag(20,pts[i].y);}
        }else{
            const bool arc=e.type==SectionEdge::Arc;
            start(arc?"ARC":"CIRCLE");tag(100,"AcDbCircle");point(e.center);tag(40,e.radius);
            if(arc){
                // Positive Z extrusion fixes DXF arcs to counterclockwise travel.
                double a=e.start,b=a+e.sweep;
                if(e.sweep<0)std::swap(a,b);
                tag(100,"AcDbArc");tag(50,degrees(a));tag(51,degrees(b));
            }
        }
    }
    void draw(const Section& s,const Bounds& box){
        tag(0,"SECTION");tag(2,"HEADER");tag(9,"$ACADVER");tag(1,"AC1015");
        tag(9,"$INSUNITS");tag(70,4);tag(9,"$MEASUREMENT");tag(70,1);
        tag(9,"$EXTMIN");point(box.lo);tag(9,"$EXTMAX");point(box.hi);
        tag(0,"ENDSEC");tag(0,"SECTION");tag(2,"TABLES");
        tag(0,"TABLE");tag(2,"LAYER");tag(5,"10");tag(330,"0");
        tag(100,"AcDbSymbolTable");tag(70,s.parts.size()+1);
        define(0);
        for(const auto& part:s.parts)define(part.id);
        tag(0,"ENDTAB");tag(0,"ENDSEC");tag(0,"SECTION");tag(2,"ENTITIES");
        for(const auto& part:s.parts)
            for(const auto& loop:part.loops)for(const auto& e:loop.edges)edge(part.id,e);
        tag(0,"ENDSEC");tag(0,"EOF");
    }
};

constexpr auto ink="#17354b",teal="#006a75",gray="#516c7d",rule="#d6e3e8",orange="#ce4627";
QString px(double n){return number(n,11);}
QString metric(double n){
    if(std::abs(n)<1.e-10)return "0";
    if(std::abs(n)<.001||std::abs(n)>=1.e7)return number(n,6);
    auto result=QString::number(n,'f',3);
    while(result.endsWith('0'))result.chop(1);
    if(result.endsWith('.'))result.chop(1);
    return result;
}
struct Sheet {
    QString xml;
    const Bounds& box;
    const Section& s;
    double width,height,scale;
    Sheet(const Bounds& b,const Section& model):box(b),s(model){
        width=b.hi.x-b.lo.x;height=b.hi.y-b.lo.y;
        scale=std::min(784./width,456./height);
    }
    double x(double u)const{return 500+((u-box.lo.x)-width/2)*scale;}
    double y(double v)const{return 420-((v-box.lo.y)-height/2)*scale;}
    QString xy(Vec v)const{return px(x(v.x))+" "+px(y(v.y));}
    void rect(double a,double b,double w,double h,QString fill,QString stroke="none"){
        xml+="<rect x='"+px(a)+"' y='"+px(b)+"' width='"+px(w)+"' height='"+px(h)+
             "' fill='"+fill+"' stroke='"+stroke+"'/>\n";
    }
    void line(double a,double b,double c,double d,QString color=rule,double sw=1){
        xml+="<path d='M"+px(a)+" "+px(b)+"L"+px(c)+" "+px(d)+"' stroke='"+color+
             "' stroke-width='"+px(sw)+"' fill='none'/>\n";
    }
    void text(double a,double b,const QString& str,int size=16,QString fill=ink,bool bold=false,
              QString anchor="start"){
        xml+="<text x='"+px(a)+"' y='"+px(b)+"' font-size='"+px(size)+"' font-weight='"+
             (bold?"700":"400")+"' fill='"+fill+"' text-anchor='"+anchor+"'>"+str.toHtmlEscaped()+"</text>\n";
    }
    void dimension(double a,double b,double span,double mm,QString axis,bool vertical){
        xml+="<g transform='translate("+px(a)+" "+px(b)+")"+(vertical?" rotate(-90)":"")+"'>\n";
        line(-7,0,span+7,0,teal);
        for(double q:{0.,span}){
            line(q,-21,q,8,teal);line(q-5,5,q+5,-5,teal,2);
        }
        text(span/2,24,axis+"   "+(box.sampled?"≈ ":"")+metric(mm),16,teal,true,"middle");
        xml+="</g>\n";
    }
    void profile(const SectionPart& part){
        QString path;
        for(const auto& loop:part.loops){
            require(!loop.edges.empty(),"Incomplete section loop.");
            path+="M"+xy(loop.edges.front().points.front());
            for(const auto& edge:loop.edges){
                auto end=xy(edge.points.back());
                if(edge.type==SectionEdge::Circle||edge.type==SectionEdge::Arc){
                    // UV is right handed, while SVG increases down the page.
                    auto r=px(edge.radius*scale);
                    auto arc="A"+r+" "+r+" 0 ";
                    if(edge.type==SectionEdge::Circle){
                        auto start=edge.points.front();
                        Vec other{2*edge.center.x-start.x,2*edge.center.y-start.y};
                        path+=arc+"0 0 "+xy(other)+arc+"0 0 "+xy(start);
                    }else{
                        path+=arc+(std::abs(edge.sweep)>180?"1 ":"0 ")+(edge.sweep<0?"1 ":"0 ")+end;
                    }
                }else if(edge.type==SectionEdge::Line)path+="L"+end;
                else for(size_t i=1;i<edge.points.size();++i)path+="L"+xy(edge.points[i]);
            }
            path+="Z";
        }
        auto id=identifier(part.id);
        xml+="<path id='part-"+id+"' d='"+path+"' fill='url(#hatch-"+id+
             ")' fill-rule='evenodd' stroke='#18384b' stroke-linejoin='round' stroke-width='1.8'>"
             "<title>"+safeText(part.name).toHtmlEscaped()+"</title></path>\n";
    }
    QString color(unsigned rgb)const{return "#"+QString::number(rgb&0xffffff,16).rightJustified(6,'0');}
    void patterns(){
        xml+="<defs>\n";
        for(const auto& p:s.parts){
            xml+="<pattern id='hatch-"+identifier(p.id)+"' patternUnits='userSpaceOnUse' width='10' height='10'"
                 " patternTransform='rotate("+QString(p.id%2?"45":"-45")+")'>\n";
            rect(0,0,10,10,"white");
            xml+="<rect width='10' height='10' fill='"+color(p.rgb)+"' fill-opacity='.27'/>\n";
            line(5,0,5,10,gray,.85);
            xml+="</pattern>\n";
        }
        xml+="</defs>\n";
    }
    void geometry(){
        rect(40,126,920,604,"white",rule);
        text(60,158,"SECTION   /   "+s.uAxis+s.vAxis+"   ·   mm",15,gray,true);
        text(940,158,"C    Area centroid",15,orange,true,"end");
        for(const auto& part:s.parts)profile(part);
        auto u=x(s.center.x),v=y(s.center.y);
        xml+="<g id='centroid' transform='translate("+px(u)+" "+px(v)+")'>\n";
        xml+="<circle cx='0' cy='0' r='8' fill='white' stroke='#ce4627' stroke-width='2'/>\n";
        line(0,-14,0,14,orange,2);line(-14,0,14,0,orange,2);
        text(14,-9,"C",15,orange,true);xml+="</g>\n";
        dimension(x(box.lo.x),y(box.lo.y)+30,width*scale,width,s.uAxis,false);
        dimension(x(box.hi.x)+28,y(box.lo.y),height*scale,height,s.vAxis,true);
    }
    void properties(){
        rect(982,126,378,604,"#f4f8fa",rule);
        rect(982,126,378,120,ink);
        text(1008,163,"SECTION AREA    /    mm²",15,"#a4d8da",true);
        text(1008,219,metric(s.area),36,"white",true);
        auto row=[&](int pos,QString label,double n){
            text(1008,pos,label,16,gray);text(1334,pos,metric(n),17,ink,true,"end");
        };
        row(285,"Perimeter  (mm)",s.perimeter);
        row(324,"Centroid  "+s.uAxis+"  (mm)",s.center.x);
        row(363,"Centroid  "+s.vAxis+"  (mm)",s.center.y);
        line(1008,393,1334,393);
        text(1008,431,"CENTROIDAL MOMENTS   /   mm⁴",15,teal,true);
        row(471,"I "+s.uAxis+s.uAxis,s.iuu);
        row(510,"I "+s.vAxis+s.vAxis,s.ivv);
        row(549,"I "+s.uAxis+s.vAxis+"   (product)",s.iuv);
        line(1008,579,1334,579);
        row(619,"Principal min",s.iMin);row(658,"Principal max",s.iMax);
        text(1008,703,"Axes parallel to the world frame",15,gray);
    }
    void legend(){
        const int rows=int(s.parts.size()+1)/2;
        for(int col=0;col<2&&col<int(s.parts.size());++col){
            int left=40+col*672;
            text(left,786,"ID",14,teal,true);
            text(left+94,786,"COMPONENT",14,teal,true);
            text(left+480,786,"AREA  /  mm²",14,teal,true,"end");
            text(left+648,786,"PERIMETER  /  mm",14,teal,true,"end");
            line(left,800,left+648,800);
            for(int i=0;i<rows&&i+rows*col<int(s.parts.size());++i){
                const auto& p=s.parts[i+rows*col];
                const int dy=829+42*i;
                text(left,dy,identifier(p.id),16,gray,true);
                rect(left+46,dy-14,28,16,color(p.rgb),rule);
                auto name=safeText(p.name);
                auto chars=name.toUcs4();
                if(chars.size()>15){
                    name.clear();
                    for(int j=0;j<14;j++){
                        const char32_t cp=chars[j];
                        name+=QString::fromUcs4(&cp,1);
                    }
                    name+="…";
                }
                text(left+94,dy,name,16);
                text(left+480,dy,metric(p.area),16,ink,true,"end");
                text(left+648,dy,metric(p.perimeter),16,ink,false,"end");
                line(left,dy+13,left+648,dy+13);
            }
        }
    }
    QByteArray draw(){
        const int h=890+42*int((s.parts.size()+1)/2);
        xml="<svg xmlns='http://www.w3.org/2000/svg' width='1400' height='"+px(h)+
            "' viewBox='0 0 1400 "+px(h)+"' font-family='DejaVu Sans, Segoe UI, sans-serif'>\n";
        xml+="<title>Zerix cross section</title>\n";
        rect(0,0,1400,h,"white");
        patterns();
        rect(40,36,7,60,teal);
        text(68,55,"ZERIX    /    SECTION ANALYSIS",16,teal,true);
        text(66,94,"Plane "+s.axis+" = "+metric(s.offset)+" mm",32,ink,true);
        text(1360,56,s.selected?"COMPONENT  "+identifier(s.selected):"ASSEMBLY",16,teal,true,"end");
        text(1360,92,QString::number(s.parts.size())+(s.parts.size()==1?" component in section":" components in section"),19,ink,false,"end");
        geometry();properties();legend();
        text(40,h-30,"Shared regions count once per component.  /  Dimensions in mm.",15,gray);
        text(1360,h-30,box.sampled?"Sampled curves    ·    Do not scale":"Do not scale",15,gray,false,"end");
        xml+="</svg>\n";
        return xml.toUtf8();
    }
};
}

void writeSectionDxf(const Section& s,const QString& path){
    Dxf file;
    file.draw(s,Bounds(s));
    save(path,"dxf",file.data);
}
void writeSectionSvg(const Section& s,const QString& path){
    const Bounds bounds(s);
    save(path,"svg",Sheet(bounds,s).draw());
}
void writeSectionCsv(const Section& s,const QString& path){
    require(!s.parts.empty(),"The plane has no section to report.");
    QByteArray result="\xef\xbb\xbf" "Normal,Offset mm,U,V,ID,Component,Regions,Area mm2,Perimeter mm,"
                      "Centroid U mm,Centroid V mm,Iuu mm4,Ivv mm4,Iuv mm4,Imin mm4,Imax mm4\r\n";
    int count=0;
    auto row=[&](int id,QString name,int regions,const auto& r,double low,double high){
        QStringList fields{s.axis,number(s.offset),s.uAxis,s.vAxis,id?QString::number(id):QString{},cell(name),
                           QString::number(regions),number(r.area),number(r.perimeter)};
        if(r.area>0)fields<<number(r.center.x)<<number(r.center.y)<<number(r.iuu)<<number(r.ivv)
                          <<number(r.iuv)<<number(low)<<number(high);
        else for(int i=0;i<7;i++)fields<<QString{};
        result+=fields.join(',').toUtf8()+"\r\n";
    };
    for(const auto& p:s.parts){
        const auto average=(p.iuu+p.ivv)/2,delta=std::hypot((p.iuu-p.ivv)/2,p.iuv);
        // Use the same principal-axis projection as the kernel. Subtracting
        // delta from average loses digits on very thin sections.
        const double phi=.5*std::atan2(2*p.iuv,p.ivv-p.iuu);
        const double c=std::cos(phi),sn=std::sin(phi);
        const double low=p.iuu*c*c+p.ivv*sn*sn-2*p.iuv*c*sn;
        row(p.id,p.name,p.regions,p,std::clamp(low,0.,average+delta),average+delta);
        count+=p.regions;
    }
    row(0,"Total",count,s,s.iMin,s.iMax);
    save(path,"csv",result);
}
}
