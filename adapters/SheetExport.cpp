#include "Assembly.h"

#include <QFileInfo>
#include <QLocale>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
QString number(double n){
    return QString::number(n,'g',QLocale::FloatingPointShortest);
}
QString nameOf(const Component& part){
    QString clean;
    for(char32_t cp:part.name.toUcs4()){
        if(cp==0xfffe||cp==0xffff||QChar::category(cp)==QChar::Other_Control||
           QChar::category(cp)==QChar::Other_Format)clean+=' ';
        else clean+=QString::fromUcs4(&cp,1);
    }
    return clean.simplified();
}

QByteArray schedule(const Component& part,const SheetPlan& plan){
    auto name=nameOf(part);
    if(!name.isEmpty()&&QString("=+-@＝＋－＠").contains(name.front()))name.prepend('\'');
    name='"'+name.replace("\"","\"\"")+'"';
    QByteArray data="\xef\xbb\xbf" "Component,Bend,Direction,Angle deg,Inside radius mm,"
                    "Straight before mm,Allowance mm,Start X mm,Center X mm,End X mm,"
                    "Straight after mm,Flat length mm,Width mm,Thickness mm,K factor\r\n";
    const auto& f=part.shape;
    double straight=f.length;
    for(size_t i=0;i<f.bends.size();++i){
        const auto& b=f.bends[i];
        const auto& s=plan.stations[i];
        QStringList row{name,QString::number(i+1),b.angle>0?"UP":"DOWN",number(b.angle),
                        number(b.radius),number(straight),number(s.allowance),number(s.start),
                        number(s.center),number(s.end),number(b.length),number(plan.flatLength),
                        number(f.width),number(f.height),number(f.kFactor)};
        data+=row.join(',').toUtf8()+"\r\n";
        straight=b.length;
    }
    return data;
}

// Keep CAM geometry separate from the annotated drawing. A laser operator
// can select CUT alone, without any text, dimensions or tangent markers.
QByteArray patternDxf(const Feature& f,const SheetPlan& plan){
    QByteArray data;
    auto tag=[&](int code,const QByteArray& value){
        data+=QByteArray::number(code)+"\r\n"+value+"\r\n";
    };
    auto coord=[&](int code,double value){tag(code,number(value).toLatin1());};
    auto corner=[&](double x,double y){coord(10,x);coord(20,y);};
    int next=32;
    auto handle=[&]{tag(5,QByteArray::number(next++,16).toUpper());};
    auto layer=[&](const char* name,const char* color){
        tag(0,"LAYER");handle();tag(330,"10");
        tag(100,"AcDbSymbolTableRecord");tag(100,"AcDbLayerTableRecord");
        tag(2,name);tag(70,"0");tag(62,color);tag(6,"CONTINUOUS");
    };
    tag(0,"SECTION");tag(2,"HEADER");tag(9,"$ACADVER");tag(1,"AC1015");
    tag(9,"$INSUNITS");tag(70,"4");tag(9,"$MEASUREMENT");tag(70,"1");
    tag(9,"$EXTMIN");corner(0,0);coord(30,0);
    tag(9,"$EXTMAX");corner(plan.flatLength,f.width);coord(30,0);
    tag(0,"ENDSEC");tag(0,"SECTION");tag(2,"TABLES");
    tag(0,"TABLE");tag(2,"LAYER");tag(5,"10");tag(330,"0");
    tag(100,"AcDbSymbolTable");tag(70,"4");
    layer("0","7");layer("CUT","7");layer("BEND_UP","5");layer("BEND_DOWN","1");
    tag(0,"ENDTAB");tag(0,"ENDSEC");tag(0,"SECTION");tag(2,"ENTITIES");
    tag(0,"LWPOLYLINE");handle();tag(100,"AcDbEntity");tag(8,"CUT");tag(100,"AcDbPolyline");
    tag(90,"4");tag(70,"1");corner(0,0);corner(plan.flatLength,0);
    corner(plan.flatLength,f.width);corner(0,f.width);
    for(size_t i=0;i<f.bends.size();++i){
        const auto x=plan.stations[i].center;
        tag(0,"LINE");handle();tag(100,"AcDbEntity");tag(8,f.bends[i].angle>0?"BEND_UP":"BEND_DOWN");
        tag(100,"AcDbLine");corner(x,0);coord(30,0);coord(11,x);coord(21,f.width);coord(31,0);
    }
    tag(0,"ENDSEC");tag(0,"EOF");
    return data;
}

constexpr auto ink="#143449",gray="#456277",rule="#c7d7e0",wash="#f1f6f9";
constexpr auto up="#006478",down="#a13b16",upDash="12 5",downDash="6 4 2 4";
QString px(double n){return QString::number(n,'g',11);}
QString metric(double n){
    if(n!=0&&std::abs(n)<0.001)return QString::number(n,'g',3);
    auto s=QString::number(n,'f',3);
    while(s.endsWith('0'))s.chop(1);
    if(s.endsWith('.'))s.chop(1);
    return s;
}
QString bendId(size_t i){return "B"+QString::number(i+1).rightJustified(2,'0');}

struct Drawing {
    const Feature& f;
    const SheetPlan& plan;
    int bottom=790-31*int(f.bends.size());
    QString xml{};

    void rect(double x,double y,double w,double h,QString fill,QString stroke="none",double sw=1){
        xml+="<rect x='"+px(x)+"' y='"+px(y)+"' width='"+px(w)+"' height='"+px(h)+
             "' fill='"+fill+"' stroke='"+stroke+"' stroke-width='"+px(sw)+"'/>\n";
    }
    void line(double x,double y,double u,double v,QString color=rule,double sw=1,QString dash={}){
        xml+="<path d='M"+px(x)+" "+px(y)+"L"+px(u)+" "+px(v)+"' fill='none' stroke='"+color+
             "' stroke-width='"+px(sw)+"'"+(dash.isEmpty()?QString{}:" stroke-dasharray='"+dash+"'")+"/>\n";
    }
    void text(double x,double y,const QString& str,int size=16,QString fill=ink,bool bold=false,
              QString anchor="start"){
        xml+="<text x='"+px(x)+"' y='"+px(y)+"' font-size='"+px(size)+"' font-weight='"+
             (bold?"700":"400")+"' fill='"+fill+"' text-anchor='"+anchor+"'>"+str.toHtmlEscaped()+"</text>\n";
    }
    void dimension(double x,double y,double extent,double mm,bool vertical){
        xml+="<g transform='translate("+px(x)+" "+px(y)+")"+(vertical?" rotate(-90)":"")+"'>\n";
        line(-7,0,extent+7,0,gray);
        for(double q:{0.,extent}){
            line(q,-20,q,8,gray);line(q-5,5,q+5,-5,gray,2);
        }
        text(extent/2,24,metric(mm),17,ink,true,"middle");
        xml+="</g>\n";
    }
    void flat(){
        rect(40,108,934,bottom-108,"white",rule);
        text(60,142,"UNFOLDED BLANK",16,up,true);
        line(363,136,411,136,ink,2);text(420,142,"Cut outline",16);
        line(555,136,603,136,up,2,upDash);text(612,142,"Bend up",16);
        line(725,136,773,136,down,2,downDash);text(782,142,"Bend down",16);
        const double scale=std::min(798./plan.flatLength,(bottom-320.)/f.width);
        const double w=plan.flatLength*scale,h=f.width*scale;
        const double x=484-w/2,y=(bottom+120-h)/2;
        const auto xAt=[&](double mm){return x+mm*scale;};

        // Push labels apart in X while preserving their order. The leaders
        // stay attached to the true bend centers even on a narrow blank.
        std::vector<double> labels;
        for(const auto& s:plan.stations)
            labels.push_back(std::max(xAt(s.center),labels.empty()?82.:labels.back()+60));
        double limit=892;
        for(auto it=labels.rbegin();it!=labels.rend();++it){
            *it=std::min(*it,limit);
            limit=*it-60;
        }
        rect(x,y,w,h,wash);
        for(size_t i=0;i<plan.stations.size();++i){
            const auto& s=plan.stations[i];
            const bool positive=f.bends[i].angle>0;
            const auto color=positive?up:down;
            const double center=xAt(s.center),label=labels[i];
            xml+="<g id='"+bendId(i)+"' data-center-mm='"+number(s.center)+
                 "' data-direction='"+(positive?"UP":"DOWN")+"'>\n";
            rect(xAt(s.start),y,s.allowance*scale,h,positive?"#c8e8ec":"#fbe1cf");
            line(center,y,center,y+h,color,2,positive?upDash:downDash);
            line(center,y,center,y-7,color);line(center,y-7,label,y-38,color);
            rect(label-23,y-62,46,24,color);
            text(label,y-45,bendId(i),15,"white",true,"middle");
            xml+="</g>\n";
        }
        rect(x,y,w,h,"none",ink,2);
        dimension(x,y+h+27,w,plan.flatLength,false);
        dimension(x+w+28,y+h,h,f.width,true);
        text(60,bottom-17,"X = 0 at the left edge. Shaded bands show bend allowances.",15,gray);
    }

    // Draw the folded mid-surface as exact circular SVG arcs, stroked
    // to the material gauge. Arc samples are only for fitting this inset.
    void folded(double top,double base){
        double x=f.length,z=0,a=0,x0=0,x1=x,z0=0,z1=0;
        auto include=[&](double u,double v){
            x0=std::min(x0,u);x1=std::max(x1,u);z0=std::min(z0,v);z1=std::max(z1,v);
        };
        auto point=[](double u,double v){return px(u)+" "+px(-v);};
        QString path="M0 0L"+point(x,z);
        for(const auto& bend:f.bends){
            const double r=bend.radius+f.height/2;
            const double sweep=bend.angle*std::numbers::pi_v<double>/180;
            const double signR=std::copysign(r,sweep);
            const double cx=x-signR*std::sin(a),cz=z+signR*std::cos(a);
            for(int j=1;j<=36;++j){
                const double t=a+sweep*j/36;
                x=cx+signR*std::sin(t);z=cz-signR*std::cos(t);
                include(x,z);
            }
            path+="A"+px(r)+" "+px(r)+" 0 0 "+(sweep>0?"0 ":"1 ")+point(x,z);
            a+=sweep;x+=bend.length*std::cos(a);z+=bend.length*std::sin(a);
            include(x,z);path+="L"+point(x,z);
        }
        const double scale=std::min(294./(x1-x0+f.height),(base-top-12)/(z1-z0+f.height));
        xml+="<g id='folded' transform='translate("+px(1178-scale*(x0+x1)/2)+" "+
             px((top+base+scale*(z0+z1))/2)+") scale("+px(scale)+")'>\n";
        xml+="<path d='"+path+"' stroke='"+ink+"' stroke-width='"+px(std::max(f.height,1.5/scale))+
             "' fill='none'/>\n";
        xml+="<circle cx='0' cy='0' r='"+px(5/scale)+"' fill='"+down+"' stroke='white' stroke-width='"+
             px(1/scale)+"'/>\n</g>\n";
    }
    void details(){
        rect(996,108,364,bottom-108,wash,rule);
        rect(996,108,364,81,ink);
        text(1016,136,"BLANK SIZE   /   mm",15,"#a4d8da",true);
        text(1016,171,metric(plan.flatLength)+" × "+metric(f.width),23,"white",true);
        auto reading=[&](int y,QString label,QString value){
            text(1016,y,label,16,gray);
            text(1340,y,value,17,ink,true,"end");
        };
        reading(219,"Thickness",metric(f.height)+" mm");
        reading(249,"K factor",QString::number(f.kFactor,'g',6));
        reading(279,"First straight",metric(f.length)+" mm");
        line(1016,295,1340,295);
        text(1016,323,"FOLDED   /   XZ",15,up,true);
        rect(1255,311,10,10,down);text(1273,322,"Start",15,gray);
        folded(333,bottom-12);
    }
    void table(){
        text(40,bottom+36,"BEND SCHEDULE",18,ink,true);
        text(1360,bottom+36,"X from left edge   /   Inside radius   /   Signed turn   /   Lengths in mm",15,gray,false,"end");
        rect(40,bottom+50,1320,38,ink);
        const int right[]={328,450,604,756,915,1060,1203,1340};
        const QStringList headers{"Angle","Radius","Allowance","Start X","Center X","End X","Before","After"};
        text(57,bottom+75,"ID",15,"white",true);text(142,bottom+75,"Turn",15,"white",true);
        for(int i=0;i<8;i++)text(right[i],bottom+75,headers[i],15,"white",true,"end");
        double straight=f.length;
        for(size_t i=0;i<f.bends.size();++i){
            const int y=bottom+110+31*int(i);
            const auto& b=f.bends[i];
            const auto& s=plan.stations[i];
            const auto color=b.angle>0?up:down;
            if(i%2==0)rect(40,y-22,1320,31,wash);
            rect(40,y-22,5,31,color);
            text(57,y,bendId(i),16,ink,true);
            text(142,y,b.angle>0?"UP":"DOWN",15,color,true);
            const QStringList fields{metric(b.angle)+"°",metric(b.radius),metric(s.allowance),metric(s.start),
                                     metric(s.center),metric(s.end),metric(straight),metric(b.length)};
            for(int j=0;j<8;j++)text(right[j],y,fields[j],16,ink,j==4,"end");
            straight=b.length;
        }
        line(40,878,1360,878);
        text(40,907,"Before and after are straight tangent lengths. Bend IDs follow the profile from the start edge.",16,gray);
        text(40,942,"Verify K factor, tooling and springback with a test bend before cutting.",16,down,true);
        text(1360,942,"A4    /    Do not scale    /    1 of 1",15,gray,true,"end");
    }
    QByteArray draw(const QString& name){
        xml="<svg xmlns='http://www.w3.org/2000/svg' width='297mm' height='210mm' viewBox='0 0 1400 990' "
            "data-length-mm='"+number(plan.flatLength)+"' data-width-mm='"+number(f.width)+
            "' font-family='DejaVu Sans, Segoe UI, sans-serif'>\n";
        xml+="<title>Zerix flat pattern · "+name.toHtmlEscaped()+"</title>\n";
        rect(0,0,1400,990,"white");
        rect(40,29,7,58,up);
        text(68,45,"ZERIX    /    SHEET METAL",16,up,true);
        text(66,85,"Flat pattern",34,ink,true);
        text(1360,45,"COMPONENT    /    "+QString::number(f.bends.size())+
             (f.bends.size()==1?" BEND":" BENDS"),16,up,true,"end");
        auto title=name.toStdU32String();
        if(title.size()>37){title.resize(36);title+=U"…";}
        text(1360,83,QString::fromStdU32String(title),23,ink,true,"end");
        flat();details();table();
        xml+="</svg>\n";
        return xml.toUtf8();
    }
};
}

void exportSheet(const Component& part,const QString& path){
    const auto ext=QFileInfo(path).suffix().toLower();
    if(ext!="dxf"&&ext!="svg"&&ext!="csv")
        throw std::runtime_error("Choose .dxf, .svg or .csv for the sheet export.");
    const auto& f=part.shape;
    if(f.kind!=Kind::Sheet)throw std::runtime_error("Select a sheet metal component to unfold.");
    const auto plan=sheetPlan(f);
    // A numerically valid allowance can still describe a self-intersecting fold.
    makeFeature(f);
    QByteArray data;
    if(ext=="dxf")data=patternDxf(f,plan);
    else if(ext=="csv")data=schedule(part,plan);
    else data=Drawing{f,plan}.draw(nameOf(part));

    QSaveFile out(path);
    if(!out.open(QIODevice::WriteOnly)||out.write(data)!=data.size()||!out.commit())
        throw std::runtime_error("Could not save the flat pattern. Check the destination folder.");
}
}
