#include "AssemblySheet.h"
#include <QSaveFile>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace zx {
namespace {
constexpr double pixelsPerMm=12; // ~305 dpi at 100% print size
constexpr auto ink="#18384b", muted="#47677a", accent="#05647b";
QString num(double n){return QString::number(n,'f',3);}
QString value(double n){return QString::number(n,'g',7);}
QString label(QString s,int limit){
    // Retain letters in all scripts, stripping control characters and markup.
    s=s.simplified();
    QString clean;
    for(char32_t cp:s.toUcs4()){
        if(cp>=32 && cp!=65534 && cp!=65535 && cp!=127)
            clean+=QString::fromUcs4(&cp,1);
        if(clean.size()>=limit){if(clean.size()<s.size())clean+="…";break;}
    }
    return clean.toHtmlEscaped();
}

struct Svg {
    QString xml=R"(<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="420mm" height="297mm" viewBox="0 0 420 297" font-family="DejaVu Sans, Segoe UI, sans-serif">
)";
    void rect(double x,double y,double w,double h,QString fill,QString stroke="none",double sw=.22){
        xml+="<rect x='"+num(x)+"' y='"+num(y)+"' width='"+num(w)+"' height='"+num(h)+
             "' fill='"+fill+"' stroke='"+stroke+"' stroke-width='"+num(sw)+"'/>\n";
    }
    void line(double x,double y,double u,double v,QString color="#b4c6ce",double sw=.22){
        xml+="<path d='M"+num(x)+" "+num(y)+"L"+num(u)+" "+num(v)+"' stroke='"+color+
             "' stroke-width='"+num(sw)+"' fill='none'/>\n";
    }
    void text(double x,double y,QString content,double size=3,QString color=ink,
              bool bold=false,QString anchor="start",bool vertical=false){
        xml+="<text text-anchor='"+anchor+"' fill='"+color+"' font-size='"+num(size)+
             "' font-weight='"+(bold?"700":"400")+"' transform='translate("+num(x)+" "+
             num(y)+")"+(vertical?" rotate(-90)":"")+"'>"+content+"</text>\n";
    }
    void dimension(double x,double y,double extent,double mm,bool vertical){
        xml+="<g transform='translate("+num(x)+" "+num(y)+")"+(vertical?" rotate(-90)":"")+"'>\n";
        // Slanted ticks keep even very small envelopes readable.
        line(-1.6,0,extent+1.6,0,accent,.19);
        for(double q:{0.,extent}){
            line(q,-5.7,q,1.8,accent,.16);
            line(q-.88,.88,q+.88,-.88,accent,.34);
        }
        text(extent/2,4.4,value(mm),3.2,accent,true,"middle");
        xml+="</g>\n";
    }
};

double dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
Vec minus(Vec a,Vec b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
struct Camera {
    Vec right,up,eye;
    Vec project(Vec p) const{return {dot(right,p),-dot(up,p),dot(eye,p)};}
};
constexpr Camera top{{1,0,0},{0,1,0},{0,0,1}};
constexpr Camera front{{1,0,0},{0,0,1},{0,-1,0}};
constexpr Camera right{{0,1,0},{0,0,1},{1,0,0}};
constexpr Camera iso{{.707106781,.707106781,0},{-.40824829,.40824829,.816496581},
                     {.577350269,-.577350269,.577350269}};

// PNG encoding for the shaded illustration without a Qt GUI or a display.
void bigEndian(QByteArray& out,uint32_t n){
    for(int i:{24,16,8,0})out.append(char((n>>i)&255));
}
void chunk(QByteArray& dst,const char* tag,const QByteArray& data){
    bigEndian(dst,uint32_t(data.size()));
    const auto at=dst.size();
    dst.append(tag,4);dst+=data;
    uint32_t crc=0xffffffff;
    for(auto i=at;i<dst.size();++i){
        crc^=static_cast<unsigned char>(dst[i]);
        for(int j=0;j<8;++j)crc=(crc>>1)^((crc&1)?0xedb88320u:0);
    }
    bigEndian(dst,~crc);
}
QString illustration(const std::vector<unsigned>& colors,int w,int h){
    QByteArray png("\x89PNG\r\n\x1a\n",8),header,raw;
    bigEndian(header,w);bigEndian(header,h);
    header.append("\x08\x02\0\0\0",5);
    chunk(png,"IHDR",header);
    raw.reserve(h*(w*3+1));
    for(int y=0;y<h;++y){
        raw.append(char(0));
        for(int x=0;x<w;++x){
            unsigned c=colors[y*w+x];
            for(int s:{16,8,0})raw.append(char((c>>s)&255));
        }
    }
    chunk(png,"IDAT",qCompress(raw,5).mid(4)); // omit Qt size prefix
    chunk(png,"IEND",{});
    return QString::fromLatin1(png.toBase64());
}

unsigned shade(unsigned rgb,Vec normal){
    Vec n=iso.project(normal);
    double light=std::max(0.,-.48*n.x-.72*n.y+.50*n.z);
    double k=.54+.53*light+.10*std::max(n.z,0.);
    double spec=std::pow(std::max(0.,.35*n.x-.62*n.y+.70*n.z),20)*46;
    unsigned out=0;
    for(int s:{16,8,0})out|=unsigned(std::clamp(k*((rgb>>s)&255)+spec+7.,0.,254.))<<s;
    return out;
}

// Front-facing mesh triangles share their internal edges in pairs.
// Remaining edges include curved silhouettes missing from the CAD feature edges.
using Key=std::array<int64_t,3>;
Key key(Vec p){return {std::llround(p.x*1e6),std::llround(p.y*1e6),std::llround(p.z*1e6)};}
struct Segment {
    Vec a,b;
    bool operator==(const Segment& o)const{return key(a)==key(o.a)&&key(b)==key(o.b);}
};
struct Hash {
    size_t operator()(const Segment& seg)const{
        size_t h=0;
        for(Vec v:{seg.a,seg.b})for(auto n:key(v))
            h^=std::hash<int64_t>{}(n)+0x9e3779b9+(h<<6)+(h>>2);
        return h;
    }
};
class View {
    Camera camera;
    Vec origin;
    int w,h;
    double k;
    std::vector<double> depth;
    std::vector<unsigned> colors;
    std::unordered_set<Segment,Hash> rim;
    QString path;
    Vec map(Vec p)const{
        const Vec a=minus(camera.project(p),origin);
        return {a.x*k+w*.5,a.y*k+h*.5,a.z*k};
    }
    void toggle(Vec a,Vec b){
        if(key(a)>key(b))std::swap(a,b);
        auto [it,inserted]=rim.insert({a,b});
        if(!inserted)rim.erase(it);
    }
    void raster(const Triangle& t,unsigned rgb){
        Vec a=map(t.a), b=map(t.b), c=map(t.c);
        Vec u=minus(b,a),v=minus(c,a);
        const double det=u.x*v.y-u.y*v.x;
        if(det>=-1e-9)return;
        toggle(a,b);toggle(b,c);toggle(c,a);
        int x0=std::max(0,int(std::floor(std::min({a.x,b.x,c.x}))));
        int x1=std::min(w-1,int(std::ceil(std::max({a.x,b.x,c.x}))));
        int y0=std::max(0,int(std::floor(std::min({a.y,b.y,c.y}))));
        int y1=std::min(h-1,int(std::ceil(std::max({a.y,b.y,c.y}))));
        const unsigned color=colors.empty()?0:shade(rgb,t.normal);
        for(int y=y0;y<=y1;++y){
            const double dy=y+.5-a.y;
            for(int x=x0;x<=x1;++x){
                double dx=x+.5-a.x;
                double pu=(dx*v.y-dy*v.x)/det,pv=(dy*u.x-dx*u.y)/det;
                if(pu< -1e-9||pv< -1e-9||pu+pv>1.000000001)continue;
                double z=a.z+pu*u.z+pv*v.z;
                int index=y*w+x;
                if(z<=depth[index])continue;
                depth[index]=z;
                if(!colors.empty())colors[index]=color;
            }
        }
    }
    bool visible(Vec p)const{
        int u=int(std::floor(p.x-.5)),v=int(std::floor(p.y-.5));
        for(int y=v;y<=v+1;++y)for(int x=u;x<=u+1;++x)
            if(x>=0&&x<w&&y>=0&&y<h&&p.z>=depth[y*w+x]-.35)return true;
        return false;
    }
    QString pt(Vec p)const{return num(p.x/pixelsPerMm)+" "+num(p.y/pixelsPerMm);}
    void stroke(Vec a,Vec b){
        Vec d=minus(b,a);
        const double length=std::hypot(d.x,d.y);
        if(length<.1)return;
        int n=int(std::ceil(length));
        auto point=[&](double f){return Vec{a.x+d.x*f,a.y+d.y*f,a.z+d.z*f};};
        int begin=-1;
        for(int i=0;i<=n;++i){
            bool show=i<n&&visible(point((i+.5)/n));
            if(show && begin<0)begin=i;
            if(!show && begin>=0){
                path+="M"+pt(point(double(begin)/n))+"L"+pt(point(double(i)/n));
                begin=-1;
            }
        }
    }
public:
    View(Camera c,Vec center,double width,double height,double scale,bool shaded)
        :camera(c),origin(center),w(int(std::ceil(width*pixelsPerMm))),h(int(std::ceil(height*pixelsPerMm))),
         k(scale*pixelsPerMm),depth(w*h,-std::numeric_limits<double>::infinity()),
         colors(shaded?w*h:0,0xffffff){}
    void draw(Svg& s,const std::vector<SheetPart>& parts,double x,double y){
        for(const auto& part:parts)for(const auto& t:part.shape->triangles)raster(t,part.rgb);
        for(const auto& edge:rim)stroke(edge.a,edge.b);
        for(const auto& part:parts)for(const auto& edge:part.shape->edges)
            for(size_t i=1;i<edge.size();++i)stroke(map(edge[i-1]),map(edge[i]));
        double width=w/pixelsPerMm,height=h/pixelsPerMm;
        s.xml+="<g transform='translate("+num(x-width/2)+" "+num(y-height/2)+")'>\n";
        if(!colors.empty())
            s.xml+="<image width='"+num(width)+"' height='"+num(height)+
                   "' xlink:href='data:image/png;base64,"+illustration(colors,w,h)+"'/>\n";
        s.xml+="<path stroke='#1e3848' fill='none' stroke-linecap='round' stroke-width='"+
               QString(colors.empty()?"0.31":"0.18")+"' d='"+path+"'/></g>\n";
    }
};
struct Range {
    Vec lo{1e100,1e100,1e100},hi{-1e100,-1e100,-1e100};
    void add(Vec v){
        lo={std::min(lo.x,v.x),std::min(lo.y,v.y),std::min(lo.z,v.z)};
        hi={std::max(hi.x,v.x),std::max(hi.y,v.y),std::max(hi.z,v.z)};
    }
    Vec center()const{return {(hi.x+lo.x)*.5,(hi.y+lo.y)*.5,(hi.z+lo.z)*.5};}
};
void partsKey(Svg& s,const std::vector<SheetPart>& parts,double x,int columns){
    const int count=int(parts.size()),rows=(count+columns-1)/columns;
    const double pitch=std::min(10.,185./rows),cw=(410-x)/columns;
    s.rect(x,28,410-x,16,"#edf3f6");
    s.text(x+5,37.7,"COMPONENTS",3.3,ink,true);
    s.text(405,37.7,QString::number(count),3.7,accent,true,"end");
    for(int col=1;col<columns;++col)s.line(x+cw*col,44,x+cw*col,254);
    for(int i=0;i<count;++i){
        double u=x+(i/rows)*cw,v=45+(i%rows)*pitch;
        double fs=columns==1?3.0:2.55;
        QString id="label"+QString::number(i);
        s.xml+="<clipPath id='"+id+"'>";
        s.rect(u+.2,v,cw-1,pitch,"white");
        s.xml+="</clipPath><g clip-path='url(#"+id+")'><title>"+label(parts[i].name,160)+"</title>";
        s.text(u+2.6,v+pitch*.5+1,QString::number(i+1).rightJustified(2,'0'),2.55,muted);
        auto color="#"+QString::number(parts[i].rgb&0xffffff,16).rightJustified(6,'0');
        s.rect(u+8.8,v+pitch*.5-1.6,3.2,3.2,color,muted,.14);
        s.text(u+14,v+pitch*.5+1,label(parts[i].name,int((cw-16)/(.64*fs))),fs);
        s.xml+="</g>\n";
        s.line(u+2,v+pitch,u+cw-2,v+pitch,"#d4e0e5",.15);
    }
    s.rect(x,235,410-x,19,"#f1f6f7");
    s.text(x+5,242,"DESIGN REVIEW",2.8,accent,true);
    s.text(x+5,248,"Verify fit and tolerances before manufacture.",2.75,muted);
}
} // namespace

void writeAssemblySheet(const std::vector<SheetPart>& parts,const QString& title,
                        const std::filesystem::path& path){
    if(parts.empty()||parts.size()>96)
        throw std::runtime_error("Drawing requires between 1 and 96 components.");
    Range bounds,projected;
    size_t triangles=0;
    for(const auto& part:parts){
        const auto* g=part.shape;
        if(!g||!g->valid||g->triangles.empty()||(triangles+=g->triangles.size())>1000000)
            throw std::runtime_error("Use valid assembled shapes with at most one million triangles.");
        bounds.add(g->low);bounds.add(g->high);
        for(const auto& t:g->triangles)for(Vec p:{t.a,t.b,t.c})projected.add(iso.project(p));
    }
    const Vec size=minus(bounds.hi,bounds.lo),isize=minus(projected.hi,projected.lo);
    for(double d:{size.x,size.y,size.z,isize.x,isize.y})
        if(!std::isfinite(d)||d<=0)throw std::runtime_error("Invalid assembly extents.");
    const int columns=(int(parts.size())+31)/32;
    const double split=columns==1?320:columns==2?301:284;
    const double width=(split-10)/2,x1=10+width/2,x2=x1+width;
    const double fit=std::min({(width-33)/size.x,(width-33)/size.y,78/size.y,78/size.z});
    // A round drawing ratio, shared by all orthographic projections.
    const double base=std::pow(10.,std::floor(std::log10(fit)));
    double scale=base;
    for(double ratio:{1.25,2.,2.5,4.,5.,8.})if(ratio*base<=fit)scale=ratio*base;
    const double isoScale=std::min((width-18)/isize.x,88/isize.y);
    Svg s;
    s.rect(0,0,420,297,"#ffffff");
    s.rect(10,10,400,18,ink);
    s.rect(10,10,2,18,"#f38531");
    s.text(17,21.5,"ZERIX",6.4,"#ffffff",true);
    s.line(47,15,47,23,"#7598ab",.35);
    s.text(53,20.8,"ASSEMBLY DRAWING",3.6,"#d6e9f2",true);
    s.text(404,20.8,"A3    /    01",3.6,"#ffffff",true,"end");
    s.line(10+width,28,10+width,254);
    s.line(10,141,split,141);
    auto panel=[&](double x,double y,QString name){
        s.line(x,y-1,x+4,y-1,accent,.65);
        s.text(x+6,y,name,2.95,muted,true);
    };
    panel(16,37,"TOP");
    panel(16+width,37,"ISOMETRIC   /   NOT TO SCALE");
    panel(16,150,"FRONT");
    panel(16+width,150,"RIGHT");
    const auto mid=bounds.center();
    View(top,top.project(mid),width-24,82,scale,false).draw(s,parts,x1,87);
    View(front,front.project(mid),width-24,82,scale,false).draw(s,parts,x1,195);
    View(right,right.project(mid),width-24,82,scale,false).draw(s,parts,x2,195);
    View(iso,projected.center(),width-13,92,isoScale,true).draw(s,parts,x2,87);
    s.dimension(x1-size.x*scale/2,195+size.z*scale/2+7,size.x*scale,size.x,false);
    s.dimension(x1+size.x*scale/2+7,195+size.z*scale/2,size.z*scale,size.z,true);
    s.dimension(x1+size.x*scale/2+7,87+size.y*scale/2,size.y*scale,size.y,true);
    partsKey(s,parts,split,columns);
    s.line(split,28,split,254,muted,.25);
    s.line(10,254,410,254,ink,.42);
    for(double x:{151.,255.,301.,357.})s.line(x,254,x,287,muted);
    s.text(16,263,"ASSEMBLY",2.8,accent,true);
    s.xml+="<clipPath id='doc'>";
    s.rect(15,266,133,19,"white");
    s.xml+="</clipPath><g clip-path='url(#doc)'>";
    s.text(16,277,title.trimmed().isEmpty()?"Untitled assembly":label(title,32),5.4,ink,true);
    s.xml+="</g>\n";
    s.text(157,263,"OVERALL SIZE   /   X × Y × Z",2.8,accent,true);
    s.text(157,276,value(size.x)+" × "+value(size.y)+" × "+value(size.z),3.9,ink,true);
    s.text(261,263,"UNITS",2.8,accent,true);s.text(261,276,"mm",4.35,ink,true);
    s.text(307,263,"SCALE",2.8,accent,true);
    s.text(307,276,scale>=1?value(scale)+":1":"1:"+value(1/scale),4.35,ink,true);
    s.text(363,263,"PROJECTION",2.8,accent,true);
    s.text(363,276,"Third angle",4.35,ink,true);
    s.rect(10,10,400,277,"none",ink,.42);
    s.xml+="</svg>\n";
    QSaveFile out(QString::fromStdU16String(path.u16string()));
    const auto bytes=s.xml.toUtf8();
    if(!out.open(QIODevice::WriteOnly)||out.write(bytes)!=bytes.size()||!out.commit())
        throw std::runtime_error("Could not save the assembly drawing.");
}
} // namespace zx
