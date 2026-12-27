#include "Kernel.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <Geom_BezierCurve.hxx>
#include <Standard_Failure.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Circ.hxx>
#include <gp_Pln.hxx>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
constexpr double pi = std::numbers::pi_v<double>;
constexpr double gap = .0001;
const gp_Ax2 axis(gp::Origin(),gp::DZ(),gp::DX());

void check(bool valid,const char* why) {
    if (!valid) throw std::runtime_error(why);
}
bool dimension(double value) { return value>=.1 && value<=10000; }
void bore(double d,double limit) {
    check(d==0 || (dimension(d) && d+2*gap<limit),
          "Bore must be zero or at least 0.1 mm, with clearance inside the stock.");
}

gp_Pnt polar(double radius,double angle,double z=0) {
    return {radius*std::cos(angle),radius*std::sin(angle),z};
}

TopoDS_Shape extrude(const TopoDS_Wire& wire,double height,double hole=0,
                     int count=0,double pcd=0,double diameter=0) {
    BRepBuilderAPI_MakeFace face(gp_Pln(axis),wire,true);
    auto drill=[&](gp_Pnt center,double d) {
        TopoDS_Wire inner=BRepBuilderAPI_MakeWire(
            BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(center,gp::DZ()),d/2)).Edge()).Wire();
        inner.Reverse();
        face.Add(inner);
    };
    if (hole>0) drill(gp::Origin(),hole);
    for (int i=0;i<count;++i) drill(polar(pcd/2,2*pi*i/count),diameter);
    check(face.IsDone(),"Cannot create the sketch face.");
    return BRepPrimAPI_MakePrism(face.Face(),gp_Vec(0,0,height)).Shape();
}

// Revolve the closed meridian in a single sweep. Its inner edge forms the
// complete bore, so the two shaft sections never share a pair of hidden caps.
TopoDS_Shape turned(const Feature& f,bool stepped) {
    check(dimension(f.length),"Outside diameter must be 0.1 to 10000 mm.");
    const double rise=stepped?f.rise:0;
    check(rise==0 || dimension(rise),"The extra height must be zero or 0.1 to 10000 mm.");
    if (rise>0) {
        check(dimension(f.hub),"Set a shoulder diameter between 0.1 and 10000 mm.");
        check(f.hub==f.length || std::abs(f.hub-f.length)>2*gap,
              "Choose equal diameters or increase the shoulder step.");
    }
    const double top=rise>0?f.hub:f.length;
    bore(f.bore,std::min(f.length,top));
    // Keep uniform round stock as the kernel's native cylindrical primitive.
    // Avoid the degenerate rotation-axis edges of a revolved solid disk.
    if(top==f.length){
        const double h=f.height+rise;
        auto stock=BRepPrimAPI_MakeCylinder(axis,f.length/2,h).Shape();
        if(!f.bore)return stock;
        auto tool=BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0,0,-1),gp::DZ()),f.bore/2,h+2).Shape();
        BRepAlgoAPI_Cut cut(stock,tool);
        check(cut.IsDone()&&!cut.HasErrors(),"Could not drill the cylindrical stock.");
        return cut.Shape();
    }
    BRepBuilderAPI_MakePolygon p;
    auto vertex=[&](double d,double z){p.Add(gp_Pnt(d/2,0,z));};
    vertex(f.bore,0);
    vertex(f.length,0);
    if (rise>0 && top!=f.length) {
        vertex(f.length,f.height);
        vertex(top,f.height);
    }
    vertex(top,f.height+rise);
    vertex(f.bore,f.height+rise);
    p.Close();
    const auto face=BRepBuilderAPI_MakeFace(p.Wire()).Face();
    return BRepPrimAPI_MakeRevol(face,gp::OZ()).Shape();
}

TopoDS_Shape flange(const Feature& f) {
    check(f.count>=0 && f.count<=64,"A flange accepts 0 to 64 bolt holes.");
    check(f.rise==0 || f.hub<=f.length,"A raised flange hub must fit inside the rim.");
    const auto blank=turned(f,true);
    if (!f.count) return blank;
    const auto center=f.rise>0?f.hub:f.bore;
    check(dimension(f.pitch) && dimension(f.diameter),"Choose a positive bolt circle and hole diameter.");
    check(f.pitch-f.diameter>center+2*gap,"The bolt holes must clear the bore and hub.");
    check(f.pitch+f.diameter+2*gap<f.length,"The bolt circle breaks through the flange rim.");
    check(f.count==1 || f.pitch*std::sin(pi/f.count)>f.diameter+gap,
          "The circular holes overlap. Reduce their count or diameter.");
    TopTools_ListOfShape objects, tools;
    objects.Append(blank);
    for (int i=0;i<f.count;++i) {
        const auto centerPoint=polar(f.pitch/2,2*pi*i/f.count,-1);
        tools.Append(BRepPrimAPI_MakeCylinder(gp_Ax2(centerPoint,gp::DZ()),
                                               f.diameter/2,f.height+2).Shape());
    }
    BRepAlgoAPI_Cut cut;
    cut.SetArguments(objects);
    cut.SetTools(tools);
    cut.Build();
    check(cut.IsDone() && !cut.HasErrors(),"Could not cut the flange bolt circle.");
    return cut.Shape();
}

TopoDS_Wire hexagon(double flats) {
    check(dimension(flats),"Across-flats dimension must be 0.1 to 10000 mm.");
    BRepBuilderAPI_MakePolygon p;
    for (int i=0;i<6;++i) p.Add(polar(flats/std::sqrt(3.),pi*i/3));
    p.Close();
    return p.Wire();
}

TopoDS_Shape bolt(const Feature& f) {
    check(dimension(f.length) && dimension(f.rise),"Choose a valid shank diameter and head height.");
    check(f.hub>f.length+2*gap,"Head width across flats must exceed the shank diameter.");
    auto head=extrude(hexagon(f.hub),f.rise);
    gp_Trsf move;
    move.SetTranslation(gp_Vec(0,0,f.height));
    head.Move(TopLoc_Location(move));
    const auto shank=BRepPrimAPI_MakeCylinder(f.length/2,f.height).Shape();
    BRepAlgoAPI_Fuse join(shank,head);
    check(join.IsDone() && !join.HasErrors(),"Could not join the bolt head to the shank.");
    return join.Shape();
}

// Complex coordinates give the base-circle involute as R exp(it)(1-it).
// Its kth derivative is R i^k exp(it)(1-k-it). Convert the Taylor series
// on [start,end] to one Bezier per flank, preserving smooth tangent changes.
TopoDS_Edge flank(double base,double angle,double start,double end,bool mirror) {
    using C=std::complex<double>;
    constexpr int n=14;
    const double sign=mirror?-1:1;
    const C origin=std::polar(base,angle+sign*start);
    const C delta(0,sign*(end-start));
    TColgp_Array1OfPnt controls(1,n+1);
    for (int j=0;j<=n;++j) {
        C scale=origin, p{};
        for (int k=0;k<=j;++k) {
            p+=scale*C(1-k,-sign*start);
            if (k<j) scale*=delta*(double(j-k)/((n-k)*(k+1)));
        }
        controls.SetValue(mirror?n-j+1:j+1,gp_Pnt(p.real(),p.imag(),0));
    }
    Handle(Geom_BezierCurve) curve=new Geom_BezierCurve(controls);
    return BRepBuilderAPI_MakeEdge(curve).Edge();
}

TopoDS_Shape gear(const Feature& f) {
    check(f.count>=12 && f.count<=96,"Choose 12 to 96 teeth for this spur gear.");
    check(f.module>=.1 && f.module<=50,"Gear module must be 0.1 to 50 mm.");
    constexpr double pressure=20*pi/180;
    const double pitchRadius=f.module*f.count/2, base=pitchRadius*std::cos(pressure);
    const double root=pitchRadius-1.25*f.module, tip=pitchRadius+f.module;
    bore(f.bore,root*2);
    check(f.webHoles>=0 && f.webHoles<=64,"A gear accepts 0 to 64 web holes.");
    if (f.webHoles>0) {
        check(dimension(f.pitch) && dimension(f.diameter),"Choose a valid web hole diameter and pitch circle.");
        check(f.pitch-f.diameter>f.bore+2*gap && f.pitch+f.diameter+2*gap<2*root,
              "Gear web holes must clear the bore and the tooth roots.");
        check(f.webHoles==1 || f.pitch*std::sin(pi/f.webHoles)>f.diameter+gap,
              "Gear web holes overlap. Reduce their count or diameter.");
    }
    // Use a short radial continuation below the base circle. Starting the
    // involute slightly above t=0 avoids a singular derivative in the kernel.
    const double start=root>base?std::sqrt(std::pow(root/base,2)-1):.001;
    const double end=std::sqrt(std::pow(tip/base,2)-1);
    const double step=2*pi/f.count;
    const double half=step/4+std::tan(pressure)-pressure;
    const double footAngle=half-(start-std::atan(start)), tipAngle=half-(end-std::atan(end));
    const double foot=base*std::sqrt(1+start*start);
    BRepBuilderAPI_MakeWire wire;
    auto arc=[&](double r,double a,double b){
        wire.Add(BRepBuilderAPI_MakeEdge(gp_Circ(axis,r),a,b).Edge());
    };
    for (int i=0;i<f.count;++i) {
        const double a=i*step;
        if (root<base) wire.Add(BRepBuilderAPI_MakeEdge(polar(root,a-footAngle),polar(foot,a-footAngle)).Edge());
        wire.Add(flank(base,a-half,start,end,false));
        arc(tip,a-tipAngle,a+tipAngle);
        wire.Add(flank(base,a+half,start,end,true));
        if (root<base) wire.Add(BRepBuilderAPI_MakeEdge(polar(foot,a+footAngle),polar(root,a+footAngle)).Edge());
        arc(root,a+footAngle,a+step-footAngle);
    }
    check(wire.IsDone(),"Could not close the involute gear profile.");
    return extrude(wire.Wire(),f.height,f.bore,f.webHoles,f.pitch,f.diameter);
}

double side(Vec a,Vec b,Vec p) {
    return ((b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x))/std::hypot(b.x-a.x,b.y-a.y);
}
bool nearEdge(Vec a,Vec b,Vec p) {
    return std::abs(side(a,b,p))<=gap &&
        p.x>=std::min(a.x,b.x)-gap && p.x<=std::max(a.x,b.x)+gap &&
        p.y>=std::min(a.y,b.y)-gap && p.y<=std::max(a.y,b.y)+gap;
}

} // namespace

std::vector<Vec> validatedProfile(std::vector<Vec> points) {
    const size_t n=points.size();
    check(n>=3 && n<=256,"Draw a closed profile with 3 to 256 vertices.");
    double twiceArea=0;
    for (size_t i=0;i<n;++i) {
        const auto a=points[i], b=points[(i+1)%n];
        check(std::abs(a.x)<=10000 && std::abs(a.y)<=10000 && a.z==0,
              "Sketch points must lie on XY within +/-10000 mm.");
        check(std::hypot(b.x-a.x,b.y-a.y)>=.01,
              "Edges must be at least 0.01 mm. Omit the repeated closing vertex.");
        twiceArea+=a.x*b.y-a.y*b.x;
    }
    for (size_t i=0;i<n;++i) {
        const auto a=points[i], b=points[(i+1)%n];
        for (size_t j=0;j<n;++j) {
            if (j==i || j==(i+1)%n) continue;
            const auto c=points[j], d=points[(j+1)%n];
            check(!nearEdge(a,b,c),"A profile vertex touches another edge.");
            if (j>i && (j+1)%n!=i)
                check(!(side(a,b,c)*side(a,b,d)<0 && side(c,d,a)*side(c,d,b)<0),
                      "The sketch crosses itself. Move a vertex or remove the crossing.");
        }
    }
    check(std::abs(twiceArea)>.0001,"Sketch area is too small.");
    if (twiceArea<0) std::reverse(points.begin(),points.end());
    return points;
}

namespace {
TopoDS_Shape sketch(const Feature& f) {
    const auto points=validatedProfile(f.points);
    BRepBuilderAPI_MakePolygon p;
    for (const auto& v:points) p.Add(gp_Pnt(v.x,v.y,0));
    p.Close();
    return extrude(p.Wire(),f.height);
}

TopoDS_Shape create(const Feature& f) {
    check(dimension(f.height),"Height must be 0.1 to 10000 mm.");
    switch(f.kind) {
    case Kind::Plate: {
        Part p;
        p.length=f.length; p.width=f.width; p.thickness=f.height; p.fillet=f.fillet;
        p.holes=f.count; p.diameter=f.count?f.diameter:8; p.pitch=f.count>1?f.pitch:20;
        auto shape=build(p).solid->shape;
        gp_Trsf move;
        move.SetTranslation(gp_Vec(-f.length/2,-f.width/2,0));
        shape.Move(TopLoc_Location(move));
        return shape;
    }
    case Kind::Cylinder: return turned(f,false);
    case Kind::Flange: return flange(f);
    case Kind::Shaft: return turned(f,true);
    case Kind::Bolt: return bolt(f);
    case Kind::Nut:
        check(f.bore>0,"A nut requires a central bore.");
        bore(f.bore,f.length);
        return extrude(hexagon(f.length),f.height,f.bore);
    case Kind::Gear: return gear(f);
    case Kind::Sketch: return sketch(f);
    case Kind::Sheet: return sheetShape(f);
    default: throw std::runtime_error("Choose a supported feature or import a STEP solid.");
    }
}
} // namespace

TopoDS_Shape mechanicalShape(const Feature& f) {
    try {
        return create(f);
    } catch (const Standard_Failure& e) {
        throw std::runtime_error(std::string("Part construction failed. ")+
            (e.GetMessageString()?e.GetMessageString():"Adjust the dimensions."));
    }
}

Geometry makeFeature(const Feature& f) {
    check(f.cuts.empty()||f.kind==Kind::Plate||f.kind==Kind::Sketch,
          "Machining is available on plates and extruded sketches.");
    if (f.kind==Kind::Loft) return loftBody(f);
    if (f.kind==Kind::Lathe) return revolveProfile(f.points,f.sweep);
    auto g=measureShape(mechanicalShape(f));
    check(g.solids==1,"Expected a single solid for this feature.");
    if(!f.cuts.empty())return mill(g,f.cuts);
    return g;
}
}
