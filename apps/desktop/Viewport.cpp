#include "Viewport.h"
#include <stdexcept>

#include <QKeyEvent>
#include <QLinearGradient>
#include <QRadialGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <tuple>
#include <unordered_map>

namespace zx {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr double isoA = .59;
constexpr double isoE = .57;
constexpr Vec axes[] = {{1,0,0}, {0,1,0}, {0,0,1}};
const QColor ink("#334b61");
const QColor orange("#ff8b28");
const QColor axisColors[] = {QColor("#d34f52"), QColor("#268559"), QColor("#326bd1")};

Vec operator+(Vec a, Vec b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
Vec operator*(Vec a, double s) { return {a.x*s,a.y*s,a.z*s}; }
double dot(Vec a, Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
double norm(Vec a) { return std::sqrt(dot(a,a)); }
Vec unit(Vec a) { double n=norm(a); return n>1e-14 ? a*(1/n) : a; }
double length(QPointF p) { return std::hypot(p.x(),p.y()); }
double cameraSpan(QSize s) { return std::max(1.,std::min(s.width()*.72,s.height()*.82)); }
double cross2(QPointF a, QPointF b) { return a.x()*b.y()-a.y()*b.x(); }
QString mm(double n) { return QString::number(n,'g',6)+QStringLiteral(" mm"); }
double niceStep(double n) {
    const double decade=std::pow(10., std::floor(std::log10(n)));
    const double v=n/decade;
    return decade*(v<1.5 ? 1 : v<3.5 ? 2 : v<7.5 ? 5 : 10);
}

struct Projected { QPointF p; double depth; };
struct Camera {
    Vec center, right, up, eye;
    QPointF origin;
    double scale=1, invDistance=0;
    QPointF direction(Vec v) const { return {dot(v,right),-dot(v,up)}; }
    Projected project(Vec point) const {
        const Vec a=point-center;
        const double z=dot(a,eye), w=1/(1-invDistance*z);
        return {origin+direction(a)*(scale*w), z*w};
    }
    Vec unproject(QPointF pixel, double depth) const {
        const QPointF d=(pixel-origin)/scale;
        return center+(right*d.x()-up*d.y()+eye*depth)*(1/(1+depth*invDistance));
    }
};

Vec corner(const Geometry& g, int index) {
    return {index&1 ? g.high.x:g.low.x,index&2 ? g.high.y:g.low.y,index&4 ? g.high.z:g.low.z};
}

// Accumulate normals only within one B-rep face. Two adjacent planar faces
// must remain crisp even if their tessellations share vertices.
struct Vertex {
    int face; Vec p;
    bool operator==(const Vertex& b) const {
        return face==b.face && p.x==b.p.x && p.y==b.p.y && p.z==b.p.z;
    }
};
struct VertexHash {
    size_t operator()(const Vertex& v) const {
        std::hash<double> h;
        return h(v.p.x)^(h(v.p.y)<<1)^(h(v.p.z)>>1)^size_t(v.face);
    }
};
using Normals=std::array<Vec,3>;
std::vector<Normals> smoothNormals(const Geometry& g) {
    if(g.triangles.size()>150000) return {};
    std::unordered_map<Vertex,Vec,VertexHash> sums;
    sums.reserve(g.triangles.size()*2);
    for(const auto& t:g.triangles)
        for(const auto& point:{t.a,t.b,t.c}) {
            Vec& n=sums[{t.face,point}];
            n=n+t.normal;
        }
    std::vector<Normals> normals;
    normals.reserve(g.triangles.size());
    for(const auto& t:g.triangles) {
        auto n=[&](Vec p) {
            Vec v=unit(sums.at({t.face,p}));
            return dot(v,t.normal)>.8 ? v:t.normal;
        };
        normals.push_back({n(t.a),n(t.b),n(t.c)});
    }
    return normals;
}

double light(Vec n,const Camera& cam) {
    // Two broad strip lights, an overhead key and a narrow grazing reflection.
    const double x=dot(n,cam.right), y=dot(n,cam.up), z=dot(n,cam.eye);
    const double key=std::max(0.,-.56*x+.68*y+.47*z);
    const double softbox=std::pow(std::max(0.,-.34*x+.41*y+.845*z),24);
    const double fill=std::pow(std::max(0.,.75*x+.18*y+.632*z),14);
    const double rim=std::pow(std::max(0.,1.-std::abs(z)),3);
    return .39+.57*key+.11*std::max(0.,n.z)+.49*softbox+.38*fill+.26*rim+.09*std::abs(x);
}

// Camera-space studio rig. Reflected direction determines whether a surface
// catches the ceiling or one of the tall side lights. The broad component
// also keeps flat stock and shapes without interpolated normals readable.
double studioLight(Vec n,const Camera& cam){
    const double x=dot(n,cam.right),y=dot(n,cam.up),z=std::abs(dot(n,cam.eye));
    const double rx=2*z*x,ry=2*z*y;
    auto box=[](double x,double width){
        double t=x/width;
        return 1./(1.+t*t*t*t);
    };
    const double left=box(rx+.75,.20)*box(ry-.08,.7);
    const double right=box(rx-.89,.13)*box(ry-.1,.85);
    const double overhead=box(ry-.78,.24)*box(rx+.14,.79);
    const double rim=1.-std::min(1.,z);
    return .26+.34*std::max(0.,-.52*x+.73*y+.44*z)+.17*std::max(0.,n.z)
         +.52*left+.68*right+.26*overhead+.42*rim*rim*rim+.09*z;
}

// A narrow highlight on the light-facing side of a B-rep edge. The picking
// buffer remains the unmodified model surface, including at clipping planes.
QRgb sheen(QRgb base,double light){
    auto channel=[&](int c){return std::clamp(int(c+(255-c)*light),0,255);};
    return qRgb(channel(qRed(base)),channel(qGreen(base)),channel(qBlue(base)));
}

QRgb shade(QColor c, double value) {
    auto channel=[&](int k, int ambient){
        double diffuse=k*std::min(1.,value), highlight=std::max(0.,value-1);
        return std::clamp(int(diffuse+(255-k)*highlight+ambient),0,255);
    };
    return qRgb(channel(c.red(),5),channel(c.green(),7),channel(c.blue(),10));
}

struct Finish {
    std::array<QRgb,512> palette{};
    QRgb hatch,cut;
    explicit Finish(QColor color) {
        for(int i=0;i<512;i++) palette[i]=shade(color,i/300.);
        cut=shade(color,1.35);
        hatch=shade(color,.74);
    }
};

QFont smallFont(const QPainter& painter, int px, bool bold=false) {
    QFont f=painter.font(); f.setPixelSize(px); f.setBold(bold); return f;
}

// Along a straight axis, a displacement t in model space projects to
// speed*t/(1-depthRate*t) pixels. Retain the press-time projection so a
// snapped preview, even one with a new bounding box, cannot feed back
// into the measurement.
struct MoveAxis {
    QPointF direction;
    double speed=0,depthRate=0,reach=0;
    double pixels(QPointF delta) const {return QPointF::dotProduct(delta,direction);}
    explicit operator bool() const {return speed>0;}
};
struct MoveProjection {
    QPointF center;
    std::array<MoveAxis,3> arms{};
    int hit(QPointF point) const {
        auto delta=point-center;
        int best=-1;
        double distance=std::numeric_limits<double>::max();
        for(int i=0;i<3;++i){
            const auto& arm=arms[i];
            if(!arm)continue;
            double along=arm.pixels(delta);
            if(along<12 || along>arm.reach+25)continue;
            const double side=std::abs(cross2(delta,arm.direction));
            const bool tip=along>arm.reach-20;
            if(side>=(tip?11.:6.))continue;
            // A short arrow's head takes precedence over a longer shaft
            // behind it when both project along the same line.
            const double score=side+(tip?0.:12.);
            if(score<distance){best=i;distance=score;}
        }
        return best;
    }
    void draw(QPainter& p,int active,int hovered,int drag,QSize size)const{
        static const QColor colors[]={QColor("#ff5969"),QColor("#56df93"),QColor("#549fff")};
        const QColor outline(12,20,31,211);
        const QColor paper("#f8fbff");
        p.save();
        p.setFont(smallFont(p,12,true));
        std::array<int,3> order{0,1,2};
        std::sort(order.begin(),order.end(),[&](int a,int b){return arms[a].reach>arms[b].reach;});
        for(int i:order){
            const auto& arm=arms[i];
            if(!arm)continue;
            const QPointF u=arm.direction,n(-u.y(),u.x());
            const bool hot=(drag>=0?drag:hovered)==i;
            const bool selected=hot||(drag<0&&active==i);
            const auto color=hot?colors[i].lighter(122):colors[i];
            const QPointF tip=center+u*arm.reach,base=tip-u*18.;
            if(drag==i){
                const QPointF extent=u*std::hypot(size.width(),size.height());
                QColor guide=color;guide.setAlpha(165);
                p.setPen(QPen(guide,1.3,Qt::DashLine));
                p.drawLine(center-extent,center+extent);
            }
            if(selected){
                QColor accent=color;accent.setAlpha(62);
                p.setPen(QPen(accent,11,Qt::SolidLine,Qt::RoundCap));
                p.drawLine(center,tip-u*6.);
            }
            p.setPen(QPen(outline,selected?6.5:5.,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(center,base+u*2.);
            p.setPen(QPen(color,selected?4.:2.8,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(center,base+u*2.);
            const auto wing=n*(selected?8.:7.);
            QLinearGradient shine(base-wing,base+wing);
            shine.setColorAt(0,color.darker(135));
            shine.setColorAt(.36,color.lighter(142));
            shine.setColorAt(.68,color);
            shine.setColorAt(1,color.darker(160));
            p.setPen(QPen(outline,1.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.setBrush(shine);
            p.drawPolygon(QPolygonF{tip,base+wing,base-wing});
            const auto label=tip+u*14.;
            p.setPen(QPen(selected?paper:color,selected?1.5:1.));
            p.setBrush(selected?color:QColor(17,24,34,238));
            p.drawEllipse(label,10.,10.);
            p.setPen(selected?QColor("#131c29"):color.lighter(125));
            p.drawText(QRectF(label-QPointF(10,10),QSizeF(20,20)),Qt::AlignCenter,QString(QChar('X'+i)));
        }
        p.setPen(QPen(outline,2.));p.setBrush(paper);
        p.drawEllipse(center,8.,8.);
        p.setPen(Qt::NoPen);p.setBrush(QColor("#202937"));
        p.drawEllipse(center,5.,5.);
        p.setBrush(drag>=0?colors[drag]:paper);
        p.drawEllipse(center,2.,2.);
        p.restore();
    }
};
// A projected circle in the plane normal to an axis. In perspective its
// denominator changes across the rim, but cancels from the angle calculation.
// Keep these coefficients from mouse-down throughout a drag.
struct Ring {
    QPointF center,u,v;
    double du=0,dv=0,front=0,radius=0;
    bool edge=false;
    QPointF at(double angle,double scale=1.)const{
        const auto x=std::cos(angle)*scale,y=std::sin(angle)*scale;
        return center+(u*x+v*y)/(1-du*x-dv*y);
    }
    double angle(QPointF point)const{
        const auto delta=point-center;
        const double sign=cross2(u,v)<0?-1:1;
        return std::atan2(sign*cross2(u,delta),sign*cross2(delta,v));
    }
    // Near grazing incidence there is no reliable inverse. Roll along the
    // tangent of the near side, which remains well defined even edge-on.
    QPointF tangent()const{
        const auto t=at(front+.01)-at(front-.01);
        return t/std::max(1.e-8,length(t));
    }
};
struct RotationDrag {
    Ring ring;
    double degrees=0,zero=0,last=0,total=0;
    void begin(Ring r,QPointF pixel){
        ring=r;
        last=r.edge?r.front:r.angle(pixel);
        zero=last-degrees*pi/180.;
        total=0;
    }
    double delta(QPointF press,QPointF point){
        if(ring.edge)total=QPointF::dotProduct(point-press,ring.tangent())/ring.radius;
        else if(length(point-ring.center)>6.){
            const double a=ring.angle(point);
            total+=std::remainder(a-last,2*pi);
            last=a;
        }
        return total*180./pi;
    }
};

struct RotationProjection {
    static constexpr int count=144;
    static constexpr double step=2*pi/count;
    QPointF center;
    double radius=0;
    struct Rim {
        Ring ring;
        std::array<QPointF,count+1> points;
        QPointF handle;
        // Squared screen distance to the polyline, including its endpoints.
        double distance(QPointF pixel)const{
            double result=std::numeric_limits<double>::max();
            for(int k=0;k<count;++k){
                const auto a=pixel-points[k],b=points[k+1]-points[k];
                const auto t=std::clamp(QPointF::dotProduct(a,b)/std::max(1.e-12,QPointF::dotProduct(b,b)),0.,1.);
                const auto d=a-b*t;
                result=std::min(result,QPointF::dotProduct(d,d));
            }
            return result;
        }
    };
    std::array<Rim,3> rims;
    RotationProjection(const Camera& cam,QSize extent,Vec pivot,const std::array<Vec,3>& basis){
        const double w=1-dot(pivot-cam.center,cam.eye)*cam.invDistance;
        if(!(w>1.e-6))return;
        center=cam.project(pivot).p;
        radius=std::clamp(.185*std::min(extent.width(),extent.height()),52.,126.);
        if(cam.invDistance>0)radius=std::min(radius,.35*cam.scale/cam.invDistance);
        if(radius<8){radius=0;return;}
        const auto axis=[&](Vec e){
            const double depth=radius*cam.invDistance*dot(e,cam.eye)/cam.scale;
            return std::pair{cam.direction(e)*radius+(center-cam.origin)*depth,depth};
        };
        for(int i=0;i<3;++i){
            auto& rim=rims[i];
            // Cyclic order makes each positive turn right-handed about X, Y or Z.
            const auto a=basis[(i+1)%3],b=basis[(i+2)%3];
            const auto [u,du]=axis(a);
            const auto [v,dv]=axis(b);
            const double front=std::atan2(dot(b,cam.eye),dot(a,cam.eye));
            rim.ring={center,u,v,du,dv,front,radius,std::abs(cross2(u,v))<.14*radius*radius};
            for(int k=0;k<=count;k++)rim.points[k]=rim.ring.at(k*step);
        }
        // Place each handle on a visible front arc, well away from the other
        // two rings. It remains a reliable grab target at an orthogonal view.
        const QRectF safe=QRectF(QPointF(),extent).adjusted(11,11,-11,-11);
        for(int i=0;i<3;++i){
            auto& rim=rims[i];
            double best=0;
            for(int k=0;k<count;k+=4){
                const auto pt=rim.points[k];
                if(!safe.contains(pt)||length(pt-center)<19.)continue;
                const auto distance=std::min(rims[(i+1)%3].distance(pt),rims[(i+2)%3].distance(pt));
                if(distance<36)continue;
                const auto score=std::min(625.,distance)+170*std::cos(k*step-rim.ring.front)
                                +std::min(100.,length(pt-center));
                if(score>best){best=score;rim.handle=pt;}
            }
        }
    }
    int hit(QPointF pixel)const{
        if(!radius||length(pixel-center)<10.)return -1;
        double best=8.*8.;
        int selected=-1;
        for(int i=0;i<3;++i){
            const auto& rim=rims[i];
            if(!rim.handle.isNull()&&length(pixel-rim.handle)<=11.)return i;
            const auto proximity=rim.distance(pixel);
            if(proximity<best){best=proximity;selected=i;}
        }
        return selected;
    }
    void draw(QPainter& p,const RotationDrag& dial,int active,int hover,int drag,QSize size)const{
        if(!radius)return;
        static const QColor colors[]={QColor("#ff6171"),QColor("#55e29b"),QColor("#5ea6ff")};
        const QColor ink(12,19,30,221),white("#f8fbff");
        const int hot=drag>=0?drag:hover;
        const int top=hot>=0?hot:active;
        p.save();
        p.setRenderHint(QPainter::Antialiasing,true);
        p.setBrush(Qt::NoBrush);
        // Draw distant arcs underneath all three front arcs.
        for(bool near:{false,true})for(int j=0;j<3;++j){
            const int i=(j+top+1)%3;
            const auto& rim=rims[i];
            const auto& ring=rim.ring;
            const bool emphasized=i==active||i==hot;
            if(!near&&ring.edge)continue;
            QPainterPath arcs;
            bool started=false;
            for(int k=0;k<count;++k){
                if((std::cos((k+.5)*step-ring.front)>=0)!=near){started=false;continue;}
                if(!started)arcs.moveTo(rim.points[k]);
                arcs.lineTo(rim.points[k+1]);
                started=true;
            }
            auto color=colors[i].lighter(i==hot?116:100);
            if(!near)color.setAlpha(emphasized?200:140);
            if(near&&emphasized){
                auto glow=color;glow.setAlpha(55);
                p.strokePath(arcs,QPen(glow,10.,Qt::SolidLine,Qt::RoundCap));
            }
            p.strokePath(arcs,QPen(ink,near?5.4:3.5,Qt::SolidLine,Qt::RoundCap));
            p.strokePath(arcs,QPen(color,near?(emphasized?3.7:2.6):1.65,Qt::SolidLine,Qt::RoundCap));
        }
        if(active>=0){
            const auto& ring=rims[active].ring;
            auto accent=colors[active];
            const double origin=dial.zero,turn=dial.degrees*pi/180.;
            if(!ring.edge){
                for(int i=0;i<72;++i){
                    const double a=origin+2*pi*i/72.;
                    const bool major=i%3==0;
                    auto from=ring.at(a,1.025),to=ring.at(a,major?1.108:1.064);
                    p.setPen(QPen(ink,major?3.:2.));p.drawLine(from,to);
                    p.setPen(QPen(major?white:accent,major?1.65:1.05));p.drawLine(from,to);
                }
            }
            if(std::abs(turn)>1.e-8){
                // The dial fills one revolution at most. The readout keeps the
                // signed total as the user turns through multiple revolutions.
                QPainterPath arc;
                const double sweep=std::clamp(turn,-2*pi,2*pi);
                const int segments=std::max(1,int(std::ceil(std::abs(sweep)/step)));
                arc.moveTo(ring.at(origin,.94));
                for(int k=1;k<=segments;++k)arc.lineTo(ring.at(origin+sweep*k/segments,.94));
                auto tint=accent;tint.setAlpha(62);
                auto fan=arc;fan.lineTo(center);fan.closeSubpath();p.fillPath(fan,tint);
                p.strokePath(arc,QPen(ink,4.5));p.strokePath(arc,QPen(white,2.2));
                p.setPen(QPen(white,1.4,Qt::DashLine));p.drawLine(center,ring.at(origin));
                const auto tip=ring.at(origin+turn);
                p.setPen(QPen(ink,4.));p.drawLine(center,tip);
                p.setPen(QPen(white,1.8));p.drawLine(center,tip);
                p.setBrush(white);p.setPen(QPen(ink,1.7));p.drawEllipse(tip,4.6,4.6);
            }
        }
        p.setFont(smallFont(p,12,true));
        for(int i=0;i<3;++i){
            const auto h=rims[i].handle;
            if(h.isNull())continue;
            const bool selected=i==hot||i==active;
            p.setBrush(selected?colors[i]:ink);
            p.setPen(QPen(selected?white:colors[i],1.5));
            p.drawEllipse(h,10.,10.);
            p.setPen(selected?ink:colors[i].lighter(115));
            p.drawText(QRectF(h-QPointF(10,10),QSizeF(20,20)),Qt::AlignCenter,QString(QChar('X'+i)));
        }
        p.setPen(QPen(ink,1.8));p.setBrush(white);p.drawEllipse(center,6.,6.);
        p.setBrush(ink);p.setPen(Qt::NoPen);p.drawEllipse(center,3.,3.);
        if(active>=0){
            const auto color=colors[active];
            const QString value=(dial.degrees>0?"+":"")+QString::number(dial.degrees,'f',2)+"°";
            const double width=p.fontMetrics().horizontalAdvance(value)+45.;
            const double x=std::clamp(center.x()-width*.5,6.,std::max(6.,size.width()-width-6.));
            double y=center.y()+radius+20;
            if(y+34>size.height())y=center.y()-radius-48;
            y=std::clamp(y,6.,std::max(6.,size.height()-34.));
            p.setBrush(QColor(19,25,35,241));p.setPen(QPen(color,1.1));
            p.drawRoundedRect(QRectF(x,y,width,27),5,5);
            p.setPen(color);p.drawText(QRectF(x+1,y,26,27),Qt::AlignCenter,QString(QChar('X'+active)));
            p.setPen(QColor("#495469"));p.drawLine(QPointF(x+26,y+5),QPointF(x+26,y+22));
            p.setPen(white);p.drawText(QRectF(x+26,y,width-26,27),Qt::AlignCenter,value);
        }
        p.restore();
    }
};

// A guide is a camera-space annotation. Its wire cages and translucent planes
// never write to the face/depth buffers and are omitted from camera exports.
struct AlignmentGuide {
    Vec low,high,targetLow,targetHigh;
    std::array<int,3> sourcePlanes,targetPlanes;
    Vec delta;

    // The original cage can move behind the eye after fitting a large change.
    static bool projectable(const Camera& cam,Vec point){
        return 1-dot(point-cam.center,cam.eye)*cam.invDistance>1.e-5;
    }
    QPointF targetPoint(const Camera& cam)const{
        const Vec center=(targetLow+targetHigh)*.5;
        return projectable(cam,center)?cam.project(center).p:QPointF{};
    }
    static QColor tint(QColor c,int alpha){c.setAlpha(alpha);return c;}

    static void cage(QPainter& p,const Camera& cam,Vec lo,Vec hi,QColor accent,
                     const std::array<int,3>& planes,bool ghost=false){
        std::array<Vec,8> points;
        std::array<QPointF,8> screen;
        for(int i=0;i<8;++i){
            points[i]={i&1?hi.x:lo.x,i&2?hi.y:lo.y,i&4?hi.z:lo.z};
            if(!projectable(cam,points[i]))return;
            screen[i]=cam.project(points[i]).p;
        }
        const QColor edge(11,23,34,145);
        p.setBrush(Qt::NoBrush);
        // Dim the back edges. Solid corner marks remain visible over similar
        // material colours even when a selected plane is edge-on.
        for(int i=0;i<8;++i)for(int axis=0;axis<3;++axis){
            if(i&(1<<axis))continue;
            const auto a=screen[i],b=screen[i|(1<<axis)];
            const auto len=length(b-a);
            if(len<.5)continue;
            int front=0;
            for(int j=0;j<3;++j)if(j!=axis)
                front+=bool(i&(1<<j))==(dot(cam.eye,axes[j])>0);
            if(ghost||!front){
                p.setPen(QPen(tint(accent,ghost?100:138),1.,Qt::DashLine));p.drawLine(a,b);
                continue;
            }
            p.setPen(QPen(tint(accent,155),1.));p.drawLine(a,b);
            const QPointF d=(b-a)*std::min(.33,8./len);
            p.setPen(QPen(edge,3.2));p.drawLine(a,a+d);p.drawLine(b,b-d);
            p.setPen(QPen(accent,1.7));p.drawLine(a,a+d);p.drawLine(b,b-d);
        }
        if(ghost)return;
        for(int axis=0;axis<3;++axis){
            const int choice=planes[axis];
            if(choice<0||choice>2)continue;
            const int u=1<<((axis+1)%3),v=1<<((axis+2)%3);
            const auto at=[&](Vec base){
                const Vec shift=axes[axis]*(dot(hi-lo,axes[axis])*.5*choice);
                return cam.project(base+shift).p;
            };
            QPolygonF plane;
            for(int i:{0,u,u|v,v})plane<<at(points[i]);
            p.setPen(QPen(edge,3.1,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.setBrush(tint(accent,25));p.drawPolygon(plane);
            p.setPen(QPen(accent,1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.setBrush(Qt::NoBrush);p.drawPolygon(plane);
            if(std::abs(cross2(plane[1]-plane[0],plane[3]-plane[0]))<1200)continue;
            p.setPen(QPen(tint(accent,175),1.,Qt::DashDotLine));
            for(int bit:{u,v}){
                const Vec start=(lo+points[bit])*.5;
                p.drawLine(at(start),at(start+(points[(u|v)^bit]-lo)));
            }
        }
    }
    void draw(QPainter& p,const Camera& cam,QSize size,bool dark)const{
        const QColor teal(dark?"#4fefd6":"#008375"),amber(dark?"#ffb453":"#c05c04");
        const QColor ink("#16212c"),paper("#f7fbff");
        const auto start=(low+high)*.5,finish=start+delta;
        const auto dist=norm(delta);
        p.save();
        if(dist>1.e-8)cage(p,cam,low,high,dark?paper:ink,sourcePlanes,true);
        cage(p,cam,targetLow,targetHigh,teal,targetPlanes);
        cage(p,cam,low+delta,high+delta,amber,sourcePlanes);
        if(projectable(cam,(targetLow+targetHigh)*.5)){
            const auto t=targetPoint(cam);
            p.setBrush(ink);p.setPen(QPen(teal,1.8));
            p.drawPolygon(QPolygonF{t+QPointF(0,-5),t+QPointF(5,0),t+QPointF(0,5),t+QPointF(-5,0)});
        }
        if(projectable(cam,start)&&projectable(cam,finish)&&dist>1.e-8){
            const auto a=cam.project(start).p,b=cam.project(finish).p;
            const auto len=length(b-a);
            if(len>=14){
                const QPointF dir=(b-a)/len,wing=QPointF(-dir.y(),dir.x())*4.5;
                const auto base=b-dir*std::min(12.,len*.5);
                p.setPen(QPen(ink,4.4));p.drawLine(a,base);
                p.setPen(QPen(paper,1.8));p.drawLine(a,base);
                p.setPen(QPen(ink,1.5));p.setBrush(paper);
                p.drawPolygon(QPolygonF{b,base+wing,base-wing});
                p.drawEllipse(a,3.4,3.4);
            }else{
                p.setPen(QPen(ink,1.6));p.setBrush(paper);p.drawEllipse(b,4.,4.);
            }
            // A single dimension follows the displacement. For combined
            // transforms give its 3D magnitude, not the foreshortened length.
            int directions=0,axis=0;
            for(int i=0;i<3;++i)if(std::abs(dot(delta,axes[i]))>1.e-8){++directions;axis=i;}
            const auto value=directions==1?dot(delta,axes[axis]):dist;
            const QString text=(directions==1?QString("Δ%1   ").arg(QChar('X'+axis)):"Δ   ")+
                               (directions==1&&value>0?"+":"")+mm(value);
            p.setFont(smallFont(p,12,true));
            const auto w=p.fontMetrics().horizontalAdvance(text)+18.;
            const auto mid=(a+b)*.5;
            const QRectF viewport(QPointF(),size);
            if(viewport.contains(mid)&&size.width()>w+40){
                const double x=std::clamp(mid.x(),w*.5+8.,size.width()-w*.5-8.);
                const double offset=std::clamp(std::abs(b.y()-a.y())*.5+38.,38.,90.);
                double y=mid.y()-offset;
                if(y<26||(y<130&&x+w*.5>size.width()-124))y=mid.y()+offset;
                y=std::clamp(y,18.,size.height()-35.);
                const QRectF box(x-w*.5,y-13,w,26);
                p.setPen(QPen(ink,2.8));p.drawLine(mid,box.center());
                p.setPen(QPen(paper,1.));p.drawLine(mid,box.center());
                p.setBrush(ink);p.setPen(QPen(amber,1.2));p.drawRoundedRect(box,5,5);
                p.setPen(paper);p.drawText(box,Qt::AlignCenter,text);
            }
        }
        p.restore();
    }
};

struct MoveGizmo {
    Vec center;
    std::array<Vec,3> directions;
    int active=-1,hovered=-1,drag=-1;
    MoveAxis pressed;
    std::optional<RotationDrag> rotation;
    RotationProjection rings(const Camera& cam,QSize extent)const{
        return RotationProjection(cam,extent,center,directions);
    }
    MoveProjection project(const Camera& cam,QSize extent) const {
        MoveProjection view;
        const double w=1-dot(center-cam.center,cam.eye)*cam.invDistance;
        if(!(w>0))return view;
        view.center=cam.project(center).p;
        const double reach=std::clamp(.15*std::min(extent.width(),extent.height()),54.,86.);
        for(int i=0;i<3;++i){
            const Vec axis=directions[i];
            const double depthRate=dot(axis,cam.eye)*cam.invDistance/w;
            const auto gradient=cam.direction(axis)*(cam.scale/w)+(view.center-cam.origin)*depthRate;
            const double speed=length(gradient),alignment=speed*w/cam.scale;
            if(alignment<.14) continue; // End-on axes cannot be dragged reliably.
            view.arms[i]={gradient/speed,speed,depthRate,reach*(.55+.45*std::min(1.,alignment))};
        }
        // At a grazing view two nonzero axes may project onto the same ray.
        // Stagger the tips, retaining the exact directions for dragging.
        for(int i=0;i<3;++i)for(int j=0;j<i;++j){
            auto& a=view.arms[i];auto& b=view.arms[j];
            if(a&&b&&QPointF::dotProduct(a.direction,b.direction)>.95){
                a.reach=reach+22.;b.reach=reach-24.;
            }
        }
        return view;
    }
};

} // namespace

struct Viewport::State {
    std::shared_ptr<const Geometry> g;
    std::vector<Normals> normals;
    double azimuth=isoA, elevation=isoE, zoom=1;
    QPointF pan;
    QString view="Isometric";
    CameraPose from{}, to{};
    std::optional<double> projectionBlend;
    double fromProjection=0;
    QColor color=QColor("#8daac5");
    bool studio=false, studioLighting=true, overlays=true, animating=false;
    bool grid=true, wire=false, visible=true, preview=false, selected=false;
    bool dimensions=true, perspective=false, measuring=false;
    std::optional<Vec> start,end;
    std::optional<std::pair<Vec,Vec>> witness;
    int face=0, firstID=0, lastID=0;
    std::vector<QColor> faceColors,facetColors;
    int section=-1;
    double fraction=.5;
    bool reverse=false;
    bool highlighted(int id) const {return firstID>0 && id>=firstID && id<=lastID;}
    double cutAt() const {
        const auto axis=axes[section];
        return dot(g->low,axis)+dot(g->high-g->low,axis)*fraction;
    }
    QPointF press,last;
    bool dragging=false, panning=false, dirty=true;
    std::optional<MoveGizmo> move;
    std::optional<AlignmentGuide> alignment;
    bool consumedPress=false; // Also swallow a release after Escape or tool teardown.
    struct Frame { Vec low, high; };
    std::optional<Frame> moveFrame;
    void anchorFrame(){
        if((move||alignment)&&g)moveFrame=Frame{g->low,g->high};
        else moveFrame.reset();
    }
    bool moving()const{return move&&move->drag>=0;}
    bool showMove()const{return move&&g&&visible&&!measuring;}
    QImage layer,shadow;
    std::vector<float> depth;
    std::vector<int> ids;

    Camera camera(QSize size) const {
        const double ca=std::cos(azimuth),sa=std::sin(azimuth);
        const double ce=std::cos(elevation),se=std::sin(elevation);
        Camera cam{{},{ca,sa,0},{-sa*se,ca*se,ce},{sa*ce,-ca*ce,se},
                   QPointF(size.width()/2.,size.height()/2.)+pan};
        if(!g) { cam.scale=4.*zoom; return cam; }
        auto bounds=moveFrame.value_or(Frame{g->low,g->high});
        cam.center=(bounds.low+bounds.high)*.5;
        const double diagonal=std::max(1e-8,norm(bounds.high-bounds.low));
        // Use the isometric view as a stable baseline during orbit.
        cam.scale=zoom*cameraSpan(size)/diagonal;
        cam.invDistance=projectionBlend.value_or(perspective?1.:0.)*.38/diagonal;
        // A very large numeric move toward the viewer could cross the
        // pinhole. Keep all corners in front of it, even in a frozen frame.
        if(moveFrame&&cam.invDistance){
            double nearDepth=0;
            for(int i=0;i<8;++i)nearDepth=std::max(nearDepth,dot(corner(*g,i)-cam.center,cam.eye));
            if(nearDepth*cam.invDistance>.9)cam.invDistance=.9/nearDepth;
        }
        return cam;
    }

    void cameraStep(QSize size,double t) {
        const double span=cameraSpan(size);
        perspective=to.perspective;
        if(t>=1.){
            // Write the original angles and zoom directly, avoiding accumulated
            // numerical error after repeated switches between inspection views.
            azimuth=to.azimuth;elevation=to.elevation;zoom=to.zoom;
            pan=to.pan*(span/to.span);view=to.orientation;
            projectionBlend.reset();
            return;
        }
        projectionBlend=std::lerp(fromProjection,double(to.perspective),t);
        azimuth=std::remainder(from.azimuth+t*std::remainder(to.azimuth-from.azimuth,2*pi),2*pi);
        elevation=std::lerp(from.elevation,to.elevation,t);
        zoom=std::exp(std::lerp(std::log(from.zoom),std::log(to.zoom),t));
        // Interpolate the focal point in model units so a zoomed-in part
        // doesn't fly out of frame halfway through a change in magnification.
        pan=(from.pan*((1-t)/(from.span*from.zoom))+to.pan*(t/(to.span*to.zoom)))*(span*zoom);
        view="Orbit";
    }

    void fit(QSize size) {
        anchorFrame();
        pan={};
        zoom=1;
        if(!g) return;
        const auto cam=camera(size);
        double x=1e-8,y=1e-8;
        for(int i=0;i<8;i++){
            const auto v=cam.project(corner(*g,i)).p-cam.origin;
            x=std::max(x,std::abs(v.x())); y=std::max(y,std::abs(v.y()));
        }
        // Compact inspection views have no witness lines or grid. Fit the
        // projected solid, since most corners of a robot's bounding box are empty.
        if(!dimensions&&(!grid||studio)&&!g->triangles.empty()){
            x=y=1e-8;
            for(const auto& t:g->triangles)for(auto vertex:{t.a,t.b,t.c}){
                const auto v=cam.project(vertex).p-cam.origin;
                x=std::max(x,std::abs(v.x()));y=std::max(y,std::abs(v.y()));
            }
            zoom=std::min(size.width()*(studio?.81:.71)/(2*x),size.height()*(studio?.78:.82)/(2*y));
            return;
        }
        // Keep room for witness lines and the compass on a small viewport.
        zoom=std::min(std::max(size.width()*.48,size.width()*.8-40)/(2*x),
                      std::max(size.height()*.46,size.height()*.82-98)/(2*y));
    }

    void drawGrid(QPainter& painter,const Camera& cam,QSize size) const {
        if(!grid || std::abs(cam.eye.z)<.06) return;
        // Project a true model-space XY grid, using the bottom of the part.
        double plane=g ? (cam.eye.z>0 ? g->low.z:g->high.z):0;
        if(moveFrame)plane=cam.eye.z>0?moveFrame->low.z:moveFrame->high.z;
        const double step=niceStep((studio?28.:34.)/cam.scale);
        const double fade=std::min(1.,std::abs(cam.eye.z)*3.);
        Vec center=cam.center;
        center.z=plane;
        const auto offset=cam.unproject(cam.origin-pan,0)-cam.center;
        center=center+offset-cam.eye*(offset.z/cam.eye.z);
        double extent=std::hypot(size.width(),size.height())/(cam.scale*std::abs(cam.eye.z));
        if(cam.invDistance) {
            // Do not cross the pinhole when projecting a vanishing line.
            center=cam.center; center.z=plane;
            extent=std::min(extent,.51/cam.invDistance);
        }
        painter.save();
        int n=std::min(175,int(std::ceil(extent/step)));
        for(int axis=0;axis<2;++axis) {
            double coord=dot(center,axes[axis]);
            double base=std::round(coord/step);
            for(int i=-n;i<=n;++i) {
                double k=base+i;
                QColor pen=k==0 ? axisColors[1-axis]:ink;
                const bool major=std::fmod(k,5)==0;
                if(studio){
                    pen=k==0 ? (axis ? QColor("#ff666e"):QColor("#72db9e")):QColor("#c8d6ef");
                    pen.setAlphaF(fade*(k==0 ? .38:major?.133:.061));
                }else pen.setAlphaF(fade*(k==0 ? .27:major?.115:.056));
                painter.setPen(QPen(pen,k==0 ? 1.1:.8));
                Vec at=center+axes[axis]*(k*step-coord);
                Vec half=axes[1-axis]*extent;
                painter.drawLine(cam.project(at-half).p,cam.project(at+half).p);
            }
        }
        painter.restore();
    }

    void groundShadow(const Camera& cam,QSize size) {
        shadow={};
        if(wire || animating || dragging || projectionBlend || section>=0 || cam.eye.z<.12 || cam.eye.z>.98 ||
           g->triangles.size()>60000) return;
        // Project onto the XY grid. A reduced-size footprint keeps the two
        // separable blur passes inexpensive and allows holes to transmit light.
        const int factor=std::max(3,std::max(size.width(),size.height())/650);
        const int w=std::max(1,size.width()/factor),h=std::max(1,size.height()/factor);
        QImage mask(w,h,QImage::Format_ARGB32_Premultiplied);
        if(mask.isNull())return;
        mask.fill(Qt::transparent);
        QPainter p(&mask);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::black);
        const Vec side=cam.right*.16+Vec{-cam.right.y,cam.right.x,0}*.12;
        auto shadowPoint=[&](Vec v){
            const auto pt=Vec{v.x,v.y,g->low.z}+side*(v.z-g->low.z);
            const auto point=cam.project(pt).p;
            return QPointF(point.x()*w/size.width(),point.y()*h/size.height());
        };
        for(const auto& t:g->triangles) {
            QPointF poly[3]={shadowPoint(t.a),shadowPoint(t.b),shadowPoint(t.c)};
            p.drawConvexPolygon(poly,3);
        }
        p.end();
        std::vector<int> a(size_t(w)*h),b(a.size());
        for(int y=0;y<h;++y) {
            auto* row=reinterpret_cast<const QRgb*>(mask.constScanLine(y));
            for(int x=0;x<w;++x)a[y*w+x]=qAlpha(row[x]);
        }
        auto blur=[&](int length,int count,int stride,int offset,int radius) {
            for(int i=0;i<count;++i){
                auto in=a.data()+i*offset;
                auto out=b.data()+i*offset;
                int sum=0;
                for(int k=-radius;k<length;++k) {
                    if(k+radius<length)sum+=in[(k+radius)*stride];
                    if(k-radius>0)sum-=in[(k-radius-1)*stride];
                    if(k>=0)out[k*stride]=sum/(2*radius+1);
                }
            }
            a.swap(b);
        };
        for(const int radius:{2,4}) {
            blur(w,h,1,w,radius);
            blur(h,w,w,1,radius);
        }
        for(int y=0;y<h;++y){
            auto* row=reinterpret_cast<QRgb*>(mask.scanLine(y));
            for(int x=0;x<w;++x)row[x]=qPremultiply(studio?qRgba(4,8,15,a[y*w+x]*64/100):qRgba(18,44,68,a[y*w+x]*24/100));
        }
        shadow=std::move(mask);
    }

    // Approximate contact occlusion from opposing depth samples. On a flat
    // plane the signed slopes cancel, even when viewed at a steep angle.
    // Ignore silhouettes, and fade out occluders far from the receiving
    // surface. Use a single result for each small supersampled pixel block.
    void contactShading(const Camera& cam,double samples){
        const int w=layer.width(),h=layer.height();
        const int stride=std::max(1,qRound(samples));
        const float pixels=float(cam.scale*samples);
        const float radius=float(std::clamp(.034*norm(g->high-g->low)*cam.scale,12.,38.)*samples);
        const float reach=radius*3.f;
        struct Tap{int offset,limit;float dist,weight;};
        // Distribute directions and radii over neighbouring pixels instead
        // of repeating the same four crosses and leaving visible shadow steps.
        // All trigonometry is outside the image loop. The pattern is fixed so
        // captures and re-rendered still frames remain deterministic.
        std::array<std::array<Tap,16>,16> kernels;
        for(int phase=0;phase<16;++phase){
            for(int i=0;i<16;++i){
                const double t=(i+(phase+.5)/16.)/16.;
                const double f=.045+.955*t*t;
                const double angle=pi*(i*.61803398875+phase*.41421356237);
                int dx=qRound(radius*f*std::cos(angle)),dy=qRound(radius*f*std::sin(angle));
                if(!dx&&!dy)dx=1;
                kernels[phase][i]={dy*w+dx,std::max(std::abs(dx),std::abs(dy)),
                                   float(std::hypot(dx,dy)),float(.097-.045*f)};
            }
        }
        constexpr int order[]={0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};
        const int cols=(w+stride-1)/stride,rows=(h+stride-1)/stride;
        std::vector<unsigned char> shade(size_t(cols)*rows),temp(shade.size());
        for(int v=0;v<rows;++v)for(int u=0;u<cols;++u){
            const int x=u*stride,y=v*stride;
            const auto& taps=kernels[order[(v%4)*4+u%4]];
            const int j=y*w+x;
            if(!ids[j])continue;
            const int edge=std::min({x,y,w-1-x,h-1-y});
            const float z=depth[j];
            float occlusion=0;
            for(const auto& tap:taps){
                if(edge<tap.limit)continue;
                const float a=(depth[j-tap.offset]-z)*pixels;
                const float b=(depth[j+tap.offset]-z)*pixels;
                if(a+b<=.055f*tap.dist)continue;
                const float high=std::max(a,b);
                if(high>=reach)continue;
                const float angle=a/(std::abs(a)+tap.dist)+b/(std::abs(b)+tap.dist);
                occlusion+=tap.weight*std::max(0.f,angle-.035f)*(1.f-high/reach);
            }
            shade[v*cols+u]=static_cast<unsigned char>(std::min(159.f,occlusion*256.f)+.5f);
        }
        // A short separable filter blends ambient visibility only within the
        // same receiving surface. It cannot soften silhouettes, facet colours,
        // direct reflections, the depth buffer, or component selection IDs.
        auto filter=[&](int j,int index,int limit,int pitch,int depthPitch){
            int sum=4*int(shade[index]),weight=4;
            for(int n=1;n<=std::min(limit,3);++n){
                for(int side:{-1,1}){
                    if(ids[j]!=ids[j+side*n*depthPitch])continue;
                    weight+=4-n;
                    sum+=(4-n)*int(shade[index+side*n*pitch]);
                }
            }
            return (sum+weight/2)/weight;
        };
        for(int v=0;v<rows;++v)for(int u=0;u<cols;++u){
            const int j=(v*w+u)*stride;
            if(ids[j])temp[v*cols+u]=filter(j,v*cols+u,std::min(u,cols-u-1),1,stride);
        }
        shade.swap(temp);
        for(int v=0;v<rows;++v)for(int u=0;u<cols;++u){
            const int x=u*stride,y=v*stride,j=y*w+x;
            if(!ids[j])continue;
            const int factor=256-filter(j,v*cols+u,std::min(v,rows-v-1),cols,w*stride);
            if(factor==256)continue;
            for(int yy=y;yy<std::min(h,y+stride);++yy){
                auto row=reinterpret_cast<QRgb*>(layer.scanLine(yy));
                for(int xx=x;xx<std::min(w,x+stride);++xx){
                    if(ids[yy*w+xx]!=ids[j])continue;
                    const auto rgb=row[xx];
                    row[xx]=qRgb(qRed(rgb)*factor>>8,qGreen(rgb)*factor>>8,qBlue(rgb)*factor>>8);
                }
            }
        }
    }

    void rasterize(const Camera& cam,QSize size,double dpr) {
        // Supersample when stationary. Bound memory on high-resolution screens.
        const double samples=std::min((animating || dragging || projectionBlend) ? 1. : std::max(2.,dpr),
            std::sqrt(6400000./std::max(1.,double(size.width())*size.height())));
        QSize target(std::max(1,qRound(size.width()*samples)),std::max(1,qRound(size.height()*samples)));
        if(!dirty && target==layer.size()) return;
        layer=QImage(target,QImage::Format_ARGB32_Premultiplied);
        if(layer.isNull()) return;
        layer.fill(Qt::transparent);
        groundShadow(cam,size);
        const int w=layer.width(), h=layer.height();
        depth.assign(size_t(w)*h,-std::numeric_limits<float>::infinity());
        ids.assign(size_t(w)*h,0);
        // A palette per distinct finish keeps the inner scanline loop small.
        // Fall back to the default finish for malformed or unassigned colours.
        const Finish base(preview ? QColor("#42c6d9"):color), picked(orange);
        std::unordered_map<QRgb,Finish> finishes;
        auto finish=[&](int id,size_t index=SIZE_MAX)->const Finish& {
            QColor c;
            if(index<facetColors.size())c=facetColors[index];
            else {
                if(id==face) return picked;
                if(id<1 || size_t(id)>faceColors.size() || preview) return base;
                c=faceColors[size_t(id-1)];
            }
            if(!c.isValid()) return base;
            const auto code=c.rgb();
            auto found=finishes.find(code);
            if(found!=finishes.end())return found->second;
            if(finishes.size()>=256) return base;
            return finishes.try_emplace(code,c).first->second;
        };
        // Projection divides by w, so a model-space plane test multiplied
        // by 1/w is affine in the projected x, y and depth coordinates.
        const bool slicing=section>=0;
        const double softboxScale=48./std::max(w,h);
        const bool polished=studio&&studioLighting&&!wire&&facetColors.empty();
        // Vary the reflection continuously over the image plane, with no
        // dependence on triangle boundaries or tessellation density.
        std::vector<double> reflection;
        if(polished){
            reflection.resize(w+h);
            for(int i=0;i<w+h;++i){
                const double u=(i-.5*w-.29*h)/std::max(w,h);
                auto strip=[](double t){return 1./(1.+t*t);};
                reflection[i]=96.*strip((u+.22)/.106)+42.*strip((u-.29)/.066)
                             -48.*strip((u-.10)/.132)-17.;
            }
        }
        const Vec axis=slicing? axes[section]:Vec{};
        const double cut=slicing? cutAt():0;
        const double plane=cut-dot(cam.center,axis);
        const double eye=dot(cam.eye,axis)-cam.invDistance*plane;
        const double cx=dot(cam.right,axis)/(cam.scale*samples);
        const double cy=-dot(cam.up,axis)/(cam.scale*samples);
        const double c0=plane+cx*(cam.origin.x()*samples-.5)+cy*(cam.origin.y()*samples-.5);
        const double sign=reverse ? -1. : 1.;
        const bool showCap=slicing && sign*eye>1e-8;
        const double tolerance=1e-10*norm(g->high-g->low);
        for(size_t i=0;i<g->triangles.size();++i) {
            const Triangle& t=g->triangles[i];
            bool crosses=false;
            if(slicing) {
                const double da=sign*(dot(t.a,axis)-cut);
                const double db=sign*(dot(t.b,axis)-cut);
                const double dc=sign*(dot(t.c,axis)-cut);
                if(std::min({da,db,dc})>tolerance) continue;
                crosses=std::max({da,db,dc})>tolerance;
            }
            const auto a=cam.project(t.a),b=cam.project(t.b),c=cam.project(t.c);
            const QPointF p=a.p*samples, q=b.p*samples, r=c.p*samples;
            const double area=cross2(q-p,r-p);
            if(!std::isfinite(area) || std::abs(area)<1e-10) continue;
            const auto bounds=[](double v,int limit) {
                return static_cast<int>(std::clamp(v,0.,double(limit)));
            };
            const int x0=bounds(std::min({p.x(),q.x(),r.x()}),w);
            const int x1=bounds(std::max({p.x(),q.x(),r.x()})+1,w);
            const int y0=bounds(std::min({p.y(),q.y(),r.y()}),h);
            const int y1=bounds(std::max({p.y(),q.y(),r.y()})+1,h);
            if(x1<=x0 || y1<=y0) continue;
            const Normals ns=normals.empty()? Normals{t.normal,t.normal,t.normal}:normals[i];
            const auto rig=polished?studioLight:light;
            const double l0=rig(ns[0],cam)*300;
            const double lu=rig(ns[1],cam)*300-l0, lv=rig(ns[2],cam)*300-l0;
            const double glint=.39+.61*std::max(0.,dot(t.normal,cam.up));
            const auto& colors=finish(t.face,i).palette;
            // A back-facing first intersection with a closed solid means
            // that the section plane crossed material along the camera ray.
            const int id=showCap && area>0 ? -t.face : t.face;
            // z / w is affine in screen coordinates for both projections.
            double du=(r.y()-p.y())/area,dv=(p.y()-q.y())/area;
            for(int y=y0;y<y1;++y) {
                const QPointF first=QPointF(x0+.5,y+.5)-p;
                double u=cross2(first,r-p)/area,v=cross2(q-p,first)/area;
                QRgb* line=reinterpret_cast<QRgb*>(layer.scanLine(y));
                const double falloff=(.5*h-y+.18*w)*softboxScale;
                for(int x=x0;x<x1;++x,u+=du,v+=dv) {
                    if(u< -1e-9 || v< -1e-9 || u+v>1.000000001) continue;
                    const double z=a.depth+(b.depth-a.depth)*u+(c.depth-a.depth)*v;
                    const int j=y*w+x;
                    if(float(z)<=depth[j]) continue;
                    if(crosses && sign*(z*eye+cx*x+cy*y-c0)>tolerance) continue;
                    depth[j]=float(z); ids[j]=id;
                    const double reflected=polished?glint*reflection[x+int(.58*y)]:falloff-.36*x*softboxScale;
                    line[x]=(!wire || face==t.face) ? colors[std::clamp(int(l0+lu*u+lv*v+reflected),0,511)]:0;
                }
            }
        }
        if(showCap) {
            const int pitch=std::max(4,qRound(9*samples));
            const int stroke=std::max(1,qRound(1.25*samples));
            for(int y=0;y<h;++y) {
                auto* line=reinterpret_cast<QRgb*>(layer.scanLine(y));
                const Finish* paint=&base;
                int previous=0;
                for(int x=0;x<w;++x) {
                    const int j=y*w+x,id=-ids[j];
                    if(id<=0)continue;
                    if(previous!=id){paint=&finish(id);previous=id;}
                    // Picking reconstructs a point on the clipping plane.
                    depth[j]=float((c0-cx*x-cy*y)/eye);
                    if(!wire || id==face) line[x]=(x+y)%pitch<stroke ? paint->hatch:paint->cut;
                }
            }
        }
        if(polished&&!slicing&&!animating&&!dragging&&!projectionBlend)contactShading(cam,samples);
        // Keep generated caps continuous across tessellation and face seams.
        const QRgb outline=selected ? orange.rgb() : preview ? qRgb(9,110,136):qRgb(37,59,80);
        for(int y=1;y<h-1;++y) {
            QRgb* line=reinterpret_cast<QRgb*>(layer.scanLine(y));
            for(int x=1;x<w-1;++x) {
                const int j=y*w+x,id=ids[j];
                if(!id)continue;
                const int f=std::abs(id);
                const bool active=highlighted(f);
                auto border=[&](int other) {
                    if(id==other)return false;
                    if(id>=0 || other>=0)return true;
                    return active!=highlighted(-other) || finish(f).cut!=finish(-other).cut;
                };
                if(border(ids[j-1]) || border(ids[j+1]) || border(ids[j-w]) || border(ids[j+w]))
                {
                    if(studio&&wire)line[x]=active||f==face?orange.rgb():qRgb(192,220,240);
                    else if(polished&&!slicing){
                        const bool silhouette=active&&(!highlighted(ids[j-1])||!highlighted(ids[j+1])||
                                                      !highlighted(ids[j-w])||!highlighted(ids[j+w]));
                        if(silhouette||f==face||selected)line[x]=qRgb(255,154,52);
                        else if(ids[j-w]!=id||ids[j-1]!=id)
                            line[x]=sheen(line[x],.35);
                        else line[x]=qRgb(qRed(line[x])*2/3,qGreen(line[x])*2/3,qBlue(line[x])*2/3);
                    }else line[x]=f==face ? (facetColors.empty()?qRgb(171,77,18):qRgb(250,255,255)):active ? qRgb(244,125,32):outline;
                }
            }
        }
        if(showCap) for(auto& id:ids)id=std::abs(id);
        dirty=false;
    }

    int indexAt(QPointF point,QSize size) const {
        if(!size.width() || !size.height() || layer.isNull()) return -1;
        int x=int(std::floor(point.x()*layer.width()/size.width()));
        int y=int(std::floor(point.y()*layer.height()/size.height()));
        return layer.rect().contains(x,y) ? y*layer.width()+x:-1;
    }

    void drawWire(QPainter& p,const Camera& cam) const {
        p.setPen(QPen(studio?QColor(158,193,212,150):QColor(48,74,96,132),.9,Qt::DashLine));
        for(auto& line:g->edges) {
            if(line.size()<2) continue;
            QPainterPath edge;
            for(size_t j=1;j<line.size();++j) {
                Vec a=line[j-1],b=line[j];
                if(section>=0) {
                    const double s=reverse ? -1. : 1.;
                    const double da=(dot(a,axes[section])-cutAt())*s;
                    const double db=(dot(b,axes[section])-cutAt())*s;
                    if(da>0 && db>0)continue;
                    if((da>0)!=(db>0)) {
                        Vec hit=a+(b-a)*(da/(da-db));
                        if(da>0)a=hit;else b=hit;
                    }
                }
                QPointF begin=cam.project(a).p;
                if(edge.isEmpty()||edge.currentPosition()!=begin)edge.moveTo(begin);
                edge.lineTo(cam.project(b).p);
            }
            p.drawPath(edge);
        }
    }

    static void label(QPainter& p,QPointF center,QString text,QColor fill,QColor textColor) {
        const QFontMetricsF metrics(p.font());
        QSizeF extent(metrics.horizontalAdvance(text)+12,metrics.height()+5);
        QRectF box(QPointF(),extent);
        box.moveCenter(center);
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(box,4,4);
        p.setPen(textColor);
        p.drawText(box,Qt::AlignCenter,text);
        p.restore();
    }

    // Pick the silhouette edge of each box axis and dimension it in model units.
    // These are exact bounding-box spans, unlike point picks on the mesh.
    void drawDimensions(QPainter& p,const Camera& cam,QSize size) const {
        if(!dimensions || size.width()<260 || size.height()<205) return;
        p.save();
        p.setFont(smallFont(p,12,true));
        const QColor dimColor=studio?QColor(201,225,250,230):QColor(49,87,117,220);
        for(int axis=0;axis<3;++axis) {
            double span=dot(g->high-g->low,axes[axis]);
            if(span<=0) continue;
            const int bit=1<<axis;
            double best=-1e30;
            QPointF a,b,n;
            for(int j=0;j<8;++j) {
                if(j&bit) continue;
                QPointF begin=cam.project(corner(*g,j)).p;
                QPointF finish=cam.project(corner(*g,j|bit)).p;
                QPointF along=finish-begin;
                const double len=length(along);
                if(len<10 || len<.25*cam.scale*span) continue;
                QPointF out(-along.y()/len,along.x()/len);
                const QPointF mid=(begin+finish)/2-cam.origin;
                double away=QPointF::dotProduct(out,mid);
                if(away<0){out=-out;away=-away;}
                // Favour dimensions below and to the right of the part.
                const double bias=axis==2 ? out.x() : out.y()-.05*out.x();
                double score=away+std::max(size.width(),size.height())*.11*bias;
                if(score>best){a=begin;b=finish;n=out;best=score;}
            }
            if(best < -1e20) continue;
            const auto v=(b-a)/length(b-a);
            const auto start=a+n*26, end=b+n*26;
            QString txt=mm(span);
            double labelW=QFontMetricsF(p.font()).horizontalAdvance(txt)+12;
            const QPointF at=(a+b)/2+n*(30+std::abs(n.x())*labelW/2);
            if(at.x()<labelW/2+3 || at.x()>size.width()-labelW/2-3 ||
                at.y()<14 || at.y()>size.height()-14) continue;
            p.setPen(QPen(studio?QColor(184,214,244,180):QColor(48,88,119,150),.8));
            for(auto point:{a,b}) p.drawLine(point+n*5,point+n*32);
            p.setPen(QPen(dimColor,1));
            p.drawLine(start,end);
            p.setBrush(dimColor);
            p.setPen(Qt::NoPen);
            for(int side: {0,1}) {
                auto tip=side ? end : start;
                auto back=tip+v*(side ? -6 : 6);
                p.drawPolygon(QPolygonF{tip,back+n*2.15,back-n*2.15});
            }
            label(p,at,txt,studio?QColor(20,25,33,240):QColor(245,249,253,235),studio?dimColor:ink);
        }
        p.restore();
    }

    void drawWitness(QPainter& p,const Camera& cam,QSize extent) const {
        if(!witness)return;
        auto [from,to]=*witness;
        const auto a=cam.project(from).p,b=cam.project(to).p;
        if(!QRectF(QPointF(),extent).intersects(QRectF(a,b).normalized().adjusted(-6,-6,6,6)))return;
        const QColor ink("#102c45"),paper("#ffffff");
        p.save();
        p.setPen(QPen(paper,5,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(a,b);
        p.setPen(QPen(ink,2,Qt::DashLine,Qt::RoundCap));
        p.drawLine(a,b);
        p.setPen(QPen(ink,2));p.setBrush(paper);p.drawEllipse(b,4.,4.);
        p.setBrush(QColor("#ffcc50"));p.drawEllipse(a,5.,5.);
        const QPointF mid=(a+b)*.5;
        const auto side=mid.x()<extent.width()*.5?1.:-1.;
        const auto dx=std::min(129.,extent.width()*.27);
        const auto target=QPointF(std::clamp(mid.x()+side*dx,65.,extent.width()-65.),
                                  std::clamp(mid.y()-46.,28.,extent.height()-28.));
        p.setPen(QPen(ink,1.3));p.drawLine(mid,target);
        p.setFont(smallFont(p,13,true));
        label(p,target,QString::number(norm(from-to),'f',3)+" mm",Qt::white,ink);
        p.restore();
    }

    void drawMeasure(QPainter& p,const Camera& cam) const {
        if(!measuring || !start) return;
        p.save();
        QPointF a=cam.project(*start).p;
        p.setPen(QPen(QColor("#ad510d"),1.4));
        p.setBrush(QColor("#ffb057"));
        if(end) {
            QPointF b=cam.project(*end).p;
            p.drawLine(a,b);
            p.drawEllipse(b,4.2,4.2);
            p.setFont(smallFont(p,12,true));
            label(p,(a+b)/2+QPointF(0,-14),QStringLiteral("≈ ")+mm(norm(*start-*end)),ink,Qt::white);
        }
        p.drawEllipse(a,4.2,4.2);
        p.restore();
    }

    struct Handle{
        int axis,sign;
        QPointF tip;
        double depth;
    };

    static QPointF pivot(QSize size){return {size.width()-62.,60.};}
    static std::array<Handle,6> handles(const Camera& cam,QSize size){
        std::array<Handle,6> items;
        int index=0;
        for(int i=0;i<3;++i)for(int sign:{-1,1}){
            items[index++]={i,sign,pivot(size)+cam.direction(axes[i])*(37.*sign),
                            dot(axes[i],cam.eye)*sign};
        }
        std::sort(items.begin(),items.end(),[](auto a,auto b){return a.depth<b.depth;});
        return items;
    }
    QString hitCompass(QPointF mouse,QSize size)const{
        if(!studio||!overlays||size.width()<220||size.height()<210||measuring)return {};
        const auto items=handles(camera(size),size);
        static const char* names[3][2]={{"Left","Right"},{"Front","Back"},{"Bottom","Top"}};
        for(auto it=items.rbegin();it!=items.rend();++it)
            if(length(mouse-it->tip)<(it->sign>0?11.:7.))return names[it->axis][it->sign>0];
        return length(mouse-pivot(size))<=7?"Iso":"";
    }
    static void drawCompass(QPainter& p,const Camera& cam,QSize size){
        const auto center=pivot(size);
        const auto items=handles(cam,size);
        const QColor colors[]={QColor("#ff6b7b"),QColor("#7bd999"),QColor("#62a5ff")};
        p.save();
        p.setPen(QPen(QColor(196,215,239,34),1));
        p.setBrush(QColor(16,21,28,58));
        p.drawEllipse(center,47.,47.);
        for(const auto& h:items){
            const QColor color=colors[h.axis];
            auto tint=color;
            tint.setAlpha(h.sign>0?220:85);
            p.setPen(QPen(tint,h.sign>0?2.:1.35,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(center,h.tip);
        }
        p.setPen(QPen(QColor("#cad4df"),1.4));
        p.setBrush(QColor("#292f37"));
        p.drawEllipse(center,4.2,4.2);
        p.setFont(smallFont(p,11,true));
        for(const auto& h:items){
            const auto color=colors[h.axis];
            if(h.sign>0){
                p.setPen(QPen(QColor("#21262e"),1.));
                p.setBrush(color);
                p.drawEllipse(h.tip,10.,10.);
                p.setPen(QColor("#151b22"));
                p.drawText(QRectF(h.tip-QPointF(10,10),QSizeF(20,20)),Qt::AlignCenter,
                           QString(QChar('X'+h.axis)));
            }else{
                p.setPen(QPen(color,1.4));
                p.setBrush(color.darker(300));
                p.drawEllipse(h.tip,4.5,4.5);
            }
        }
        p.restore();
    }

    void drawOverlay(QPainter& p,const Camera& cam,QSize size) const {
        p.save();
        const QColor foreground=studio?QColor("#d5ddea"):ink;
        const QColor muted=studio?QColor("#acbacd"):ink;
        p.setPen(foreground);
        p.setFont(smallFont(p,12,true));
        const int w=size.width(),h=size.height();
        if(w>=265) p.drawText(QPointF(16,25),view);
        if(w>=305) {
            p.setPen(muted);
            p.setFont(smallFont(p,11));
            p.drawText(QPointF(16,43),perspective ? "Perspective" : "Orthographic");
        }
        if(section>=0 && g && w>=305 && visible) {
            p.setFont(smallFont(p,11,true));p.setPen(studio?QColor("#80ddf5"):QColor("#236a80"));
            p.drawText(QPointF(16,62),QString("Section  %1  %2").arg(QChar('X'+section)).arg(mm(cutAt())));
        }
        if(studio&&w>=220&&h>=210)drawCompass(p,cam,size);
        else if(w>=220 && h>=210) {
            // Axis triad with near axes drawn last so the direction is unambiguous.
            const QPointF center(w-58,58);
            std::array<int,3> order={0,1,2};
            std::sort(order.begin(),order.end(),[&](int a,int b){
                return dot(axes[a],cam.eye)<dot(axes[b],cam.eye);
            });
            p.setFont(smallFont(p,11,true));
            for(int i:order) {
                QPointF vector=cam.direction(axes[i])*35;
                p.setPen(QPen(axisColors[i],1,Qt::DotLine));
                p.drawLine(center,center-vector*.72);
                p.setPen(QPen(axisColors[i],2,Qt::SolidLine,Qt::RoundCap));
                p.drawLine(center,center+vector);
                p.setPen(Qt::NoPen);
                p.setBrush(axisColors[i]);
                p.drawEllipse(center+vector,9,9);
                p.setPen(Qt::white);
                p.drawText(QRectF(center+vector-QPointF(9,9),QSizeF(18,18)),Qt::AlignCenter,
                           QString(QChar('X'+i)));
            }
        }
        if(!perspective && w>=280 && h>=180) {
            const double step=niceStep(65/cam.scale);
            const QPointF a(18,h-20),b=a+QPointF(step*cam.scale,0),tick(0,4);
            p.setPen(QPen(muted,1.3));
            p.drawLine(a,b);p.drawLine(a-tick,a+tick);p.drawLine(b-tick,b+tick);
            p.setFont(smallFont(p,11,!studio));
            p.drawText(b+QPointF(8,4),mm(step));
        }
        if(w>=330 && h>=150) {
            p.setFont(smallFont(p,11,true));
            QString state;
            if(!visible) state="Part hidden";
            else if(measuring) state=!start || end ? "Pick first point":"Pick second point";
            else if(preview) state="Preview";
            else if(face) state=QStringLiteral("Face %1").arg(face);
            if(!state.isEmpty()) {
                double offset=QFontMetricsF(p.font()).horizontalAdvance(state)/2+22;
                label(p,QPointF(w-offset,h-22),state,ink,Qt::white);
            }
        }
        p.restore();
    }
    void paintScene(QPainter& p,QSize extent,double dpr){
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        QLinearGradient bg(0,0,0,extent.height());
        bg.setColorAt(0,QColor("#dce6f0"));
        bg.setColorAt(.62,QColor("#eaf0f6"));
        bg.setColorAt(1,QColor("#f5f8fb"));
        if(studio){
            QRadialGradient light(QPointF(extent.width()*.46,extent.height()*.42),
                                  std::max(1.,std::hypot(extent.width(),extent.height())*.59));
            light.setColorAt(0,QColor("#393f48"));
            light.setColorAt(.68,QColor("#2b3038"));
            light.setColorAt(1,QColor("#1c2026"));
            p.fillRect(QRect(QPoint(),extent),light);
        }else p.fillRect(QRect(QPoint(),extent),bg);
        const auto cam=camera(extent);
        drawGrid(p,cam,extent);
        if(g && visible) {
            rasterize(cam,extent,dpr);
            if(!shadow.isNull())p.drawImage(QRect(QPoint(),extent),shadow);
            if(wire) drawWire(p,cam);
            p.drawImage(QRect(QPoint(),extent),layer);
            drawDimensions(p,cam,extent);
            drawMeasure(p,cam);
            drawWitness(p,cam,extent);
        }
    }
};

Viewport::Viewport(QWidget* parent): QWidget(parent),d(std::make_unique<State>()) {
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(220,180);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setAttribute(Qt::WA_OpaquePaintEvent);
    flight.setDuration(360);
    flight.setStartValue(0.);
    flight.setEndValue(1.);
    flight.setEasingCurve(QEasingCurve::InOutCubic);
    connect(&flight,&QVariantAnimation::valueChanged,this,[this](const QVariant& v){
        d->cameraStep(size(),v.toDouble());
        refresh();
    });
}
Viewport::~Viewport() = default;

Viewport::CameraPose Viewport::cameraPose() const {
    return {d->azimuth,d->elevation,d->zoom,d->pan,cameraSpan(size()),d->perspective,d->view};
}
bool Viewport::cameraMoving() const {return flight.state()==QAbstractAnimation::Running;}
void Viewport::cancelCameraMove(){
    if(!cameraMoving())return;
    flight.stop();
    d->projectionBlend.reset();
    refresh();
}
void Viewport::restoreCamera(const CameraPose& pose,bool animated){
    if(!(pose.span>0&&pose.zoom>0)||!std::isfinite(pose.span)||!std::isfinite(pose.zoom)||
       !std::isfinite(pose.azimuth)||!std::isfinite(pose.elevation)||
       !std::isfinite(pose.pan.x())||!std::isfinite(pose.pan.y()))return;
    // A second recall can arrive halfway between the two projections.
    d->fromProjection=d->projectionBlend.value_or(d->perspective?1.:0.);
    cancelCameraMove();
    d->from=cameraPose();
    d->to=pose;
    if(animated){d->cameraStep(size(),0.);flight.start();}
    else {d->cameraStep(size(),1.);refresh();}
}

void Viewport::refresh(){d->dirty=true; update();}
Viewport::InitialFrame Viewport::prepareInitialFrame(){
    Q_ASSERT(!isVisible() && d->layer.isNull());
    fitAll();
    const auto extent=size();
    const auto ratio=devicePixelRatioF();
    // Private software-renderer state, including the fitted camera, materials,
    // immutable mesh and normals. No widget or QPixmap access in the worker.
    auto frame=std::make_shared<State>(*d);
    return {
        [frame,extent,ratio]{if(frame->g)frame->rasterize(frame->camera(extent),extent,ratio);},
        [this,frame,extent,ratio]{
            if(size()!=extent||devicePixelRatioF()!=ratio||frame->g!=d->g){
                fitAll();
                return;
            }
            if(frame->dirty)return; // A null image can be retried on first paint.
            d->layer=std::move(frame->layer);
            d->shadow=std::move(frame->shadow);
            d->depth=std::move(frame->depth);
            d->ids=std::move(frame->ids);
            d->dirty=false;
        }
    };
}
void Viewport::setGeometryData(std::shared_ptr<const Geometry> g,bool fit) {
    d->g=std::move(g);
    if(!d->g||!d->moveFrame)d->anchorFrame();
    if(!d->g){
        d->layer={};d->shadow={};
        d->ids.clear();d->depth.clear();
    }
    d->normals=d->g ? smoothNormals(*d->g) : std::vector<Normals>{};
    d->face=0; d->selected=false;
    d->witness.reset();
    d->faceColors.clear();d->facetColors.clear();d->firstID=d->lastID=0;
    d->start.reset(); d->end.reset();
    if(fit){cancelCameraMove();d->fit(size());}
    refresh();
}
void Viewport::fitAll(){cancelCameraMove();d->fit(size());refresh();}
void Viewport::orient(QString name) {
    if(name=="Front"){d->azimuth=0;d->elevation=0;}
    else if(name=="Top"){d->azimuth=0;d->elevation=pi/2;}
    else if(name=="Right"){d->azimuth=pi/2;d->elevation=0;}
    else if(name=="Back"){d->azimuth=pi;d->elevation=0;}
    else if(name=="Left"){d->azimuth=-pi/2;d->elevation=0;}
    else if(name=="Bottom"){d->azimuth=0;d->elevation=-pi/2;}
    else {d->azimuth=isoA;d->elevation=isoE;name="Isometric";}
    d->view=name;
    fitAll();
}
void Viewport::setStudio(bool enabled){d->studio=enabled;refresh();}
void Viewport::setStudioLighting(bool enabled){d->studioLighting=enabled;refresh();}
void Viewport::setOverlays(bool enabled){d->overlays=enabled;update();}
void Viewport::setAnimating(bool enabled){
    if(d->animating!=enabled){d->animating=enabled;refresh();}
}
void Viewport::setGrid(bool enabled){d->grid=enabled;update();}
void Viewport::setWireframe(bool enabled){d->wire=enabled;refresh();}
void Viewport::setPartVisible(bool enabled){d->visible=enabled;update();}
void Viewport::setPreview(bool enabled){d->preview=enabled; refresh();}
void Viewport::setMeasure(bool enabled){
    d->measuring=enabled;d->start.reset();d->end.reset();
    setCursor(enabled ? Qt::CrossCursor:Qt::ArrowCursor);
    update();
}
void Viewport::setFaceColors(const std::vector<QColor>& colors) {
    d->faceColors=colors;refresh();
}
void Viewport::setFacetColors(std::vector<QColor> colors) {
    if(!colors.empty()&&(!d->g||colors.size()!=d->g->triangles.size()))
        throw std::runtime_error("Expected one analysis colour per triangle.");
    d->facetColors=std::move(colors);
    refresh();
}
void Viewport::setHighlight(int firstFace,int lastFace) {
    if(firstFace<=0 || lastFace<firstFace)firstFace=lastFace=0;
    if(d->face<firstFace || d->face>lastFace)d->face=0;
    d->firstID=firstFace;d->lastID=lastFace;refresh();
}
void Viewport::setSection(int axis,double fraction,bool reverse) {
    d->section=(axis>=0 && axis<3 && std::isfinite(fraction)) ? axis:-1;
    d->fraction=d->section<0 ? .5:std::clamp(fraction,0.,1.);
    d->reverse=reverse; d->face=0;
    d->start.reset();d->end.reset();refresh();
}
void Viewport::setWitness(Vec from,Vec to){d->witness=std::pair{from,to};update();}
void Viewport::clearWitness(){d->witness.reset();update();}
void Viewport::setColor(QColor color){if(color.isValid()) {d->color=color;refresh();}}
void Viewport::setSelected(bool enabled){d->selected=enabled;if(!enabled)d->face=0;refresh();}
void Viewport::setDimensions(bool enabled){d->dimensions=enabled;update();}
void Viewport::setPerspective(bool enabled){cancelCameraMove();d->perspective=enabled;refresh();}

void Viewport::setMoveGizmo(Vec worldCenter,std::array<Vec,3> worldUnitAxes,int activeAxis){
    if(d->alignment||(d->move&&d->move->rotation))clearMoveGizmo();
    if(!d->move){
        d->move.emplace();
        d->anchorFrame();
        setMouseTracking(true);
    }
    d->move->center=worldCenter;
    d->move->directions=worldUnitAxes;
    d->move->active=activeAxis;
    update();
}
void Viewport::setRotationGizmo(Vec pivot,std::array<Vec,3> basis,int active,double degrees){
    if(d->alignment||(d->move&&!d->move->rotation))clearMoveGizmo();
    if(!d->move){
        d->move.emplace();
        d->move->rotation.emplace();
        d->anchorFrame();
        setMouseTracking(true);
    }
    auto& move=*d->move;
    if(active!=move.active&&!d->moving())move.rotation->zero=0;
    move.active=active>=0&&active<3?active:-1;
    move.center=pivot;move.directions=basis;
    move.rotation->degrees=std::isfinite(degrees)?degrees:0;
    update();
}
QPointF Viewport::rotationHandle(int axis)const{
    if(axis<0||axis>=3||!d->showMove()||!d->move->rotation)return {};
    return d->move->rings(d->camera(size()),size()).rims[axis].handle;
}
void Viewport::setAlignmentGuide(Vec sourceLow,Vec sourceHigh,Vec targetLow,Vec targetHigh,
                                 std::array<int,3> sourcePlanes,std::array<int,3> targetPlanes,Vec delta){
    if(d->move)clearMoveGizmo();
    const bool opening=!d->alignment;
    d->alignment=AlignmentGuide{sourceLow,sourceHigh,targetLow,targetHigh,sourcePlanes,targetPlanes,delta};
    if(opening)d->anchorFrame();
    update();
}
QPointF Viewport::alignmentTargetPoint()const{
    return d->alignment&&d->g&&d->visible&&!d->measuring?d->alignment->targetPoint(d->camera(size())):QPointF{};
}
void Viewport::clearAlignmentGuide(){
    if(!d->alignment)return;
    d->alignment.reset();d->moveFrame.reset();
    refresh();
}
void Viewport::clearMoveGizmo(){
    if(d->alignment)clearAlignmentGuide();
    if(!d->move)return;
    if(d->moving())d->dragging=false;
    d->move.reset();
    d->moveFrame.reset();
    setMouseTracking(false);
    setCursor(d->measuring?Qt::CrossCursor:Qt::ArrowCursor);
    refresh();
}
QPointF Viewport::moveHandle(int axis)const{
    if(axis<0||axis>=3||!d->showMove()||d->move->rotation)return {};
    auto view=d->move->project(d->camera(size()),size());
    const auto& arm=view.arms[axis];
    return arm?view.center+arm.direction*(arm.reach-9.):QPointF{};
}
void Viewport::moveTo(QPointF pixel){
    if(pixel==d->last||!d->moving())return;
    d->last=pixel;
    if(auto& rotation=d->move->rotation){
        if(!d->dragging&&length(pixel-d->press)<2.)return;
        d->dragging=true;
        const auto degrees=rotation->delta(d->press,pixel);
        if(onMoveDrag)onMoveDrag(degrees);
        return;
    }
    const auto& axis=d->move->pressed;
    const double pixels=axis.pixels(pixel-d->press);
    if(!d->dragging&&std::abs(pixels)<2.)return;
    const double rate=axis.speed+pixels*axis.depthRate;
    if(rate<axis.speed*.01)return; // Cursor beyond the axis vanishing point.
    d->dragging=true;
    if(onMoveDrag)onMoveDrag(pixels/rate);
}
void Viewport::endMove(bool accept){
    if(!d->moving())return;
    d->move->drag=d->move->hovered=-1;
    d->dragging=false;
    setCursor(d->measuring?Qt::CrossCursor:Qt::ArrowCursor);
    refresh();
    if(onMoveEnd)onMoveEnd(accept);
}
bool Viewport::event(QEvent* e){
    if(d&&d->moving()){
        // While the pointer owns the axis, a shortcut such as Fit must
        // not rebase the camera used to convert pixels to millimetres.
        if(e->type()==QEvent::ShortcutOverride){
            e->accept();return true;
        }
        if(e->type()==QEvent::WindowDeactivate||e->type()==QEvent::UngrabMouse)
            endMove(false);
    }
    return QWidget::event(e);
}
void Viewport::leaveEvent(QEvent* e){
    if(d->move&&!d->moving()&&d->move->hovered>=0){
        d->move->hovered=-1;setCursor(d->measuring?Qt::CrossCursor:Qt::ArrowCursor);
        update();
    }
    QWidget::leaveEvent(e);
}

void Viewport::paintEvent(QPaintEvent*) {
    QPainter p(this);
    d->paintScene(p,size(),devicePixelRatioF());
    if(d->alignment&&d->g&&d->visible&&!d->measuring)
        d->alignment->draw(p,d->camera(size()),size(),d->studio);
    if(d->overlays)d->drawOverlay(p,d->camera(size()),size());
    if(d->showMove()){
        const auto& move=*d->move;
        if(move.rotation)move.rings(d->camera(size()),size()).draw(p,*move.rotation,move.active,move.hovered,move.drag,size());
        else move.project(d->camera(size()),size()).draw(p,move.active,move.hovered,move.drag,size());
    }
}

std::vector<QImage> Viewport::renderShots(const std::vector<Shot>& shots) const {
    // All poses share one private rasterizer. Exclude live selection tools
    // and screen-space controls, keep the same visible geometry and section.
    State pass;
    pass.studio=d->studio;pass.studioLighting=d->studioLighting;
    pass.g=d->g;pass.normals=d->normals;pass.color=d->color;
    pass.faceColors=d->faceColors;pass.facetColors=d->facetColors;pass.visible=d->visible;pass.wire=d->wire;
    pass.firstID=d->firstID;pass.lastID=d->lastID;
    pass.grid=d->grid;pass.dimensions=d->dimensions;pass.witness=d->witness;
    pass.section=d->section;pass.reverse=d->reverse;pass.fraction=d->fraction;
    std::vector<QImage> images;
    for(const auto& shot:shots){
        pass.to=shot.pose;
        pass.cameraStep(shot.size,1.);
        pass.dirty=true;
        QImage image(shot.size,QImage::Format_RGB32);
        if(image.isNull())throw std::runtime_error("Not enough memory for the camera sheet.");
        QPainter p(&image);
        pass.paintScene(p,shot.size,1.);
        p.end();
        if(pass.dirty)throw std::runtime_error("The camera view could not be rendered.");
        images.emplace_back(std::move(image));
    }
    return images;
}

void Viewport::zoomAt(QPointF pixel,double factor) {
    if((!d->g&&!d->studio) || !std::isfinite(factor)) return;
    cancelCameraMove();
    const auto origin=d->camera(size()).origin;
    const double newZoom=std::clamp(d->zoom*factor,.04,150.);
    d->pan+=(pixel-origin)*(1-newZoom/d->zoom);
    d->zoom=newZoom;
    refresh();
}
void Viewport::wheelEvent(QWheelEvent* e) {
    if(d->moving()){e->accept();return;}
    const double steps=e->angleDelta().y() ? e->angleDelta().y()/120. : e->pixelDelta().y()/45.;
    zoomAt(e->position(),std::pow(1.16,steps));
    e->accept();
}

void Viewport::pick(QPointF point) {
    if(!d->g || !d->visible) return;
    const Camera cam=d->camera(size());
    d->rasterize(cam,size(),devicePixelRatioF());
    const int idx=d->indexAt(point,size());
    int face=idx<0 ? 0 : d->ids[idx];
    if(d->measuring && face) {
        int w=d->layer.width(), h=d->layer.height();
        QPointF pixel(((idx%w)+.5)*width()/w,((idx/w)+.5)*height()/h);
        Vec pos=cam.unproject(pixel,d->depth[idx]);
        if(!d->start || d->end) {
            d->start=pos;d->end.reset();
            if(onStatus) onStatus("Select another point on the visible surface.");
        } else {
            d->end=pos;
            if(onStatus) onStatus(QStringLiteral("Mesh distance ≈ ")+mm(norm(*d->end-*d->start)));
        }
        update();
    } else if(!d->measuring) {
        d->face=face;d->selected=false;
        if(onPick) onPick(face);
        refresh();
    }
}

void Viewport::mousePressEvent(QMouseEvent* e) {
    if(e->button()!=Qt::LeftButton && e->button()!=Qt::MiddleButton && e->button()!=Qt::RightButton) return;
    if(d->moving()){
        if(e->button()==Qt::RightButton)endMove(false);
        return;
    }
    cancelCameraMove();
    d->consumedPress=false;
    d->press=d->last=e->position();
    d->dragging=false;
    d->panning=e->button()==Qt::RightButton || e->modifiers().testFlag(Qt::ShiftModifier);
    setFocus(Qt::MouseFocusReason);
    if(e->button()==Qt::LeftButton&&d->showMove()&&onMoveBegin){
        const auto cam=d->camera(size());
        const auto begin=[&](int axis,bool rotation){
            if(axis<0)return false;
            d->consumedPress=true;
            if(!onMoveBegin(axis)||!d->showMove()||bool(d->move->rotation)!=rotation)return false;
            d->move->drag=axis;
            setCursor(Qt::ClosedHandCursor);update();
            return true;
        };
        if(d->move->rotation){
            const auto view=d->move->rings(cam,size());
            const int axis=view.hit(e->position());
            if(begin(axis,true)){
                // Axis changes reset the angle. The panel may defer its preview
                // to the next frame, so never inherit the old ring's offset.
                if(axis!=d->move->active)d->move->rotation->degrees=0;
                d->move->rotation->begin(view.rims[axis].ring,d->press);
            }
        }else{
            const auto view=d->move->project(cam,size());
            const int axis=view.hit(e->position());
            if(begin(axis,false))d->move->pressed=view.arms[axis];
        }
    }
}

void Viewport::mouseMoveEvent(QMouseEvent* e) {
    if(d->consumedPress&&e->buttons()){
        if(e->buttons()&Qt::LeftButton)moveTo(e->position());
        return;
    }
    if(!e->buttons()&&d->showMove()&&onMoveBegin&&!d->moving()){
        const auto cam=d->camera(size());
        const int hit=d->move->rotation?d->move->rings(cam,size()).hit(e->position()):
                                          d->move->project(cam,size()).hit(e->position());
        if(hit!=d->move->hovered){
            d->move->hovered=hit;
            setCursor(hit>=0?Qt::OpenHandCursor:Qt::ArrowCursor);
            update();
        }
        return;
    }
    if((!d->g&&!d->studio) || !(e->buttons()&(Qt::LeftButton|Qt::MiddleButton|Qt::RightButton))) return;
    if(!d->dragging && length(e->position()-d->press)<3.) return;
    d->dragging=true;
    QPointF delta=e->position()-d->last;d->last=e->position();
    if(d->panning) {
        d->pan+=delta;setCursor(Qt::ClosedHandCursor);
    } else {
        d->azimuth=std::remainder(d->azimuth-delta.x()*.008,2*pi);
        d->elevation=std::clamp(d->elevation+delta.y()*.008,-pi/2,pi/2);
        d->view="Orbit";setCursor(Qt::SizeAllCursor);
    }
    refresh();
}
void Viewport::mouseReleaseEvent(QMouseEvent* e) {
    if(d->consumedPress){
        if(e->button()==Qt::LeftButton){
            moveTo(e->position());
            d->consumedPress=false;
            endMove(true);
        }
        return;
    }
    if(d->dragging) {
        d->dragging=false;refresh();
    } else if(e->button()==Qt::LeftButton) {
        const auto target=d->hitCompass(e->position(),size());
        if(!target.isEmpty())orient(target);
        else if(!d->move)pick(e->position());
    }
    setCursor(d->measuring ? Qt::CrossCursor:Qt::ArrowCursor);
}
void Viewport::keyPressEvent(QKeyEvent* e) {
    if(d->moving()){
        if(e->key()==Qt::Key_Escape)endMove(false);
        e->accept();return;
    }
    bool reverse=e->modifiers().testFlag(Qt::ControlModifier);
    if((d->move||d->alignment)&&reverse&&e->key()>=Qt::Key_1&&e->key()<=Qt::Key_4){e->accept();return;}
    switch(e->key()) {
    case Qt::Key_0: orient("Iso");break;
    case Qt::Key_1: orient(reverse ? "Back":"Front");break;
    case Qt::Key_3: orient(reverse ? "Left":"Right");break;
    case Qt::Key_7: orient(reverse ? "Bottom":"Top");break;
    case Qt::Key_F: case Qt::Key_Period: fitAll();break;
    case Qt::Key_Escape:
        cancelCameraMove();
        d->start.reset(); d->end.reset(); d->face=0; d->selected=false;
        if(onPick) onPick(0);
        refresh(); break;
    default: QWidget::keyPressEvent(e);
    }
}
} // namespace zx
