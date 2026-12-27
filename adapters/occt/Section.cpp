#include "adapters/Section.h"
#include "Kernel.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepTools.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Circ.hxx>
#include <gp_Pln.hxx>
#include <gp_Trsf.hxx>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace zx {
namespace {
constexpr double pi=std::numbers::pi_v<double>;
constexpr double deflection=.01; // mm, for display and non-circular curve export
void check(bool valid,const char* why){
    if(!valid)throw std::runtime_error(why);
}

struct Frame {
    int u,v,n; // Cartesian indices, zero based
    Vec project(Vec p) const {
        const double a[]={p.x,p.y,p.z};
        return {a[u],a[v],a[n]};
    }
    Vec project(const gp_Pnt& p) const {
        return {p.Coord(u+1),p.Coord(v+1),p.Coord(n+1)};
    }
    gp_Dir direction(int axis) const {
        return gp_Dir(axis==0,axis==1,axis==2);
    }
};
Frame frame(const QString& axis){
    if(axis=="X")return {1,2,0};
    if(axis=="Y")return {2,0,1};
    if(axis=="Z")return {0,1,2};
    throw std::runtime_error("Choose world axis X, Y or Z.");
}

double angle(double degrees){
    degrees=std::fmod(degrees,360.);
    return degrees<0?degrees+360:degrees;
}

struct Budget {
    int points=500000,edges=20000;
    void reserve(int n){
        check(n>=2&&n<=points,"Section exceeds the display point limit. Select one component.");
        points-=n;
    }
};

// A cut is calculated near the origin to preserve small area moments at long
// assembly offsets. Only the returned coordinates are moved back to world UV.
struct Plane {
    Frame axes;
    Vec origin; // world UVW
    Budget& budget;
    Vec project(const gp_Pnt& p) const {
        const auto uv=axes.project(p);
        Vec result{uv.x+origin.x,uv.y+origin.y};
        check(std::isfinite(result.x)&&std::isfinite(result.y),"Invalid section coordinates.");
        return result;
    }

    SectionEdge trace(const TopoDS_Edge& edge) const {
        check(--budget.edges>=0,"Section exceeds the edge limit. Select one component.");
        BRepAdaptor_Curve curve(edge);
        const double a=curve.FirstParameter(),b=curve.LastParameter();
        const bool reversed=edge.Orientation()==TopAbs_REVERSED;
        SectionEdge result;
        auto& points=result.points;
        if(curve.GetType()==GeomAbs_Line){
            budget.reserve(2);
            points={project(curve.Value(a)),project(curve.Value(b))};
        }else if(curve.GetType()==GeomAbs_Circle){
            const auto c=curve.Circle();
            const auto center=axes.project(c.Location()),start=axes.project(curve.Value(reversed?b:a));
            result.center=project(c.Location());
            result.radius=c.Radius();
            const double sign=(c.Axis().Direction().Coord(axes.n+1)>0?1.:-1.)*(reversed?-1.:1.);
            result.start=angle(std::atan2(start.y-center.y,start.x-center.x)*180/pi);
            const bool closed=std::abs(b-a-2*pi)<1.e-10;
            result.type=closed?SectionEdge::Circle:SectionEdge::Arc;
            result.sweep=sign*(closed?360.:(b-a)*180/pi);
            // 4 degrees or a chord with the requested sagitta, whichever is finer.
            const double step=std::min(pi/45,4*std::asin(std::sqrt(std::min(1.,deflection/(2*result.radius)))));
            const double segments=std::ceil((b-a)/step);
            check(segments>=1&&segments<budget.points,"Circular section exceeds the point limit.");
            const int count=std::max(2,int(segments));
            budget.reserve(count+1);
            points.reserve(count+1);
            for(int i=0;i<=count;++i)points.push_back(project(curve.Value(std::lerp(a,b,double(i)/count))));
        }else{
            result.type=SectionEdge::Polyline;
            GCPnts_QuasiUniformDeflection sample(curve,deflection,a,b,GeomAbs_C0);
            check(sample.IsDone(),"Could not sample a section curve.");
            budget.reserve(sample.NbPoints());
            points.reserve(sample.NbPoints());
            for(int i=1;i<=sample.NbPoints();++i)points.push_back(project(sample.Value(i)));
        }
        if(reversed)std::reverse(points.begin(),points.end());
        return result;
    }

    void boundary(SectionPart& part,const TopoDS_Wire& wire,const TopoDS_Face& face,bool hole) const {
        SectionLoop loop;
        loop.hole=hole;
        int expected=0;
        for(TopExp_Explorer it(wire,TopAbs_EDGE);it.More();it.Next()){
            const auto& edge=TopoDS::Edge(it.Current());
            if(!BRep_Tool::Degenerated(edge)&&edge.Orientation()!=TopAbs_INTERNAL)++expected;
        }
        if(!expected)return; // tangent seam, no boundary
        for(BRepTools_WireExplorer it(wire,face);it.More();it.Next()){
            const auto& edge=it.Current();
            if(BRep_Tool::Degenerated(edge)||edge.Orientation()==TopAbs_INTERNAL)continue;
            loop.edges.push_back(trace(edge));
            if(loop.edges.back().type==SectionEdge::Polyline){
                // Fixed-order quadrature can miss sharp speed changes on an
                // eccentric ellipse. Integrate the curve adaptively.
                part.perimeter+=GCPnts_AbscissaPoint::Length(BRepAdaptor_Curve(edge),1.e-9);
            }else{
                GProp_GProps length;
                BRepGProp::LinearProperties(edge,length);
                part.perimeter+=length.Mass();
            }
        }
        check(int(loop.edges.size())==expected,"Incomplete section boundary. Move the plane slightly.");
        const Vec ref=loop.edges[0].points.front();
        Vec last=ref;
        double signedArea=0;
        for(const auto& edge:loop.edges){
            for(const auto& p:edge.points){
                signedArea+=(last.x-ref.x)*(p.y-ref.y)-(last.y-ref.y)*(p.x-ref.x);
                last=p;
            }
        }
        check(std::abs(signedArea)>0,"Thin section could not be displayed. Move the plane slightly.");
        if((signedArea<0)!=hole){
            std::reverse(loop.edges.begin(),loop.edges.end());
            for(auto& e:loop.edges){
                std::reverse(e.points.begin(),e.points.end());
                if(e.type==SectionEdge::Arc||e.type==SectionEdge::Circle){
                    e.start=angle(e.start+e.sweep);
                    e.sweep=-e.sweep;
                }
            }
        }
        part.loops.push_back(std::move(loop));
    }
};

void intersect(SectionPart& part,const Geometry& g,const Frame& f,double offset,Budget& budget){
    const auto lo=f.project(g.low),hi=f.project(g.high);
    if(offset<lo.z-1.e-7||offset>hi.z+1.e-7)return;
    const Vec mid{std::midpoint(g.low.x,g.high.x),std::midpoint(g.low.y,g.high.y),std::midpoint(g.low.z,g.high.z)};
    const Plane plane{f,f.project(mid),budget};
    gp_Trsf move;
    move.SetTranslation(gp_Vec(-mid.x,-mid.y,-mid.z));
    gp_Pnt p(0,0,0);
    p.SetCoord(f.n+1,offset-plane.origin.z);
    const gp_Pln cut(gp_Ax3(p,f.direction(f.n),f.direction(f.u)));
    const double du=(hi.x-lo.x)*.5+1,dv=(hi.y-lo.y)*.5+1;
    TopTools_ListOfShape objects,tools;
    objects.Append(g.solid->shape.Moved(TopLoc_Location(move)));
    tools.Append(BRepBuilderAPI_MakeFace(cut,-du,du,-dv,dv).Face());
    BRepAlgoAPI_Common common;
    common.SetArguments(objects);common.SetTools(tools);
    common.SetNonDestructive(true);
    common.Build();
    check(common.IsDone()&&!common.HasErrors()&&!common.Shape().IsNull(),"Solid section failed.");
    if(!TopExp_Explorer(common.Shape(),TopAbs_FACE).More())return;
    // At a pocket floor the common may contain several touching coplanar
    // faces. Remove their shared edges to avoid counting the seam twice.
    common.SimplifyResult(true,true);
    const auto& shape=common.Shape();
    check(!shape.IsNull()&&BRepCheck_Analyzer(shape).IsValid(),"Invalid section boundary. Move the plane slightly.");
    for(TopExp_Explorer it(shape,TopAbs_FACE);it.More();it.Next()){
        const auto& face=TopoDS::Face(it.Current());
        const auto outer=BRepTools::OuterWire(face);
        check(!outer.IsNull(),"Missing section outline.");
        ++part.regions;
        for(TopExp_Explorer wires(face,TopAbs_WIRE);wires.More();wires.Next()){
            const auto& wire=TopoDS::Wire(wires.Current());
            plane.boundary(part,wire,face,!wire.IsSame(outer));
        }
    }
    GProp_GProps properties;
    BRepGProp::SurfaceProperties(shape,properties,1.e-10);
    part.area=properties.Mass();
    part.center=plane.project(properties.CentreOfMass());
    const auto matrix=properties.MatrixOfInertia();
    part.iuu=matrix.Value(f.u+1,f.u+1);
    part.ivv=matrix.Value(f.v+1,f.v+1);
    part.iuv=-matrix.Value(f.u+1,f.v+1);
    check(part.regions>0&&!part.loops.empty()&&part.area>0&&part.perimeter>0&&
          part.iuu>=0&&part.ivv>=0&&std::isfinite(part.area+part.perimeter+part.iuu+part.ivv+std::abs(part.iuv)),
          "Degenerate or invalid section. Move the plane slightly.");
}
}

std::pair<double,double> sectionRange(const Build& b,const QString& axis,int id){
    const auto f=frame(axis);
    check(!b.world.empty()&&id>=0&&id<=int(b.world.size()),"Unknown component in section.");
    double low=std::numeric_limits<double>::infinity(),high=-low;
    for(int i=0;i<int(b.world.size());++i){
        if(id&&id!=i+1)continue;
        const auto& body=b.world[i];
        check(body&&body->valid&&body->solid&&!body->solid->shape.IsNull()&&body->solids>0,"Section needs a closed solid.");
        auto a=f.project(body->low),z=f.project(body->high);
        check(a.x<z.x&&a.y<z.y&&a.z<z.z&&std::isfinite((z.x-a.x)+(z.y-a.y)+(z.z-a.z)),"Invalid solid bounds.");
        low=std::min(low,a.z);high=std::max(high,z.z);
    }
    return {low,high};
}

Section sectionAt(const Assembly& a,const Build& b,const QString& axis,double offset,int id){
    check(a.parts.size()==b.world.size(),"Rebuild the assembly before measuring a section.");
    check(std::isfinite(offset),"A section requires a finite offset.");
    const auto f=frame(axis);
    sectionRange(b,axis,id);
    Section result;
    result.axis=axis;result.offset=offset;result.selected=id;
    result.uAxis=QString("XYZ").mid(f.u,1);result.vAxis=QString("XYZ").mid(f.v,1);
    Budget budget;
    for(int i=0;i<int(b.world.size());++i){
        if(id&&id!=i+1)continue;
        SectionPart part;
        part.id=i+1;part.name=a.parts[i].name;part.rgb=a.parts[i].rgb;
        try{
            intersect(part,*b.world[i],f,offset,budget);
        }catch(const Standard_Failure& e){
            throw std::runtime_error("Section of component "+std::to_string(i+1)+" failed. "+
                                     (e.GetMessageString()?e.GetMessageString():"Adjust the section plane."));
        }catch(const std::runtime_error& e){
            throw std::runtime_error("Component "+std::to_string(i+1)+": "+e.what());
        }
        if(!part.regions)continue;
        // A section through overlapping components counts each independently.
        result.area+=part.area;
        result.perimeter+=part.perimeter;
        result.center.x+=(part.center.x-result.center.x)*(part.area/result.area);
        result.center.y+=(part.center.y-result.center.y)*(part.area/result.area);
        result.parts.push_back(std::move(part));
    }
    for(const auto& part:result.parts){
        const double u=part.center.x-result.center.x,v=part.center.y-result.center.y;
        result.iuu+=part.iuu+part.area*v*v;
        result.ivv+=part.ivv+part.area*u*u;
        result.iuv+=part.iuv+part.area*u*v;
    }
    const double avg=(result.iuu+result.ivv)/2;
    const double delta=std::hypot((result.iuu-result.ivv)/2,result.iuv);
    check(std::isfinite(avg+delta)&&avg-delta>=-1.e-10*avg,"Invalid section moments.");
    result.iMax=avg+delta;
    // Evaluating avg-delta directly can lose the whole smaller moment for
    // widely spaced bodies. Project each contribution onto the principal axis.
    const double phi=.5*std::atan2(2*result.iuv,result.ivv-result.iuu);
    const double c=std::cos(phi),s=std::sin(phi);
    for(const auto& part:result.parts){
        const double arm=(part.center.y-result.center.y)*c-(part.center.x-result.center.x)*s;
        const double central=part.iuu*c*c+part.ivv*s*s-2*part.iuv*c*s;
        result.iMin+=std::max(0.,central)+part.area*arm*arm;
    }
    result.iMin=std::min(result.iMin,result.iMax);
    return result;
}
} // namespace zx
