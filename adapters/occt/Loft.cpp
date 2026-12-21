#include "Kernel.h"
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepLib.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <Geom_BSplineSurface.hxx>
#include <Standard_Failure.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Pln.hxx>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
constexpr double pi=std::numbers::pi_v<double>;
void check(bool valid,const char* why) {
    if (!valid) throw std::runtime_error(why);
}

// At normalized height t an ellipse is a translated unit circle transformed by
// this 2x2 matrix. Interpolate the matrix entries, so the input profiles are
// met exactly and the correspondence of their local X and Y axes is preserved.
struct Section {
    double a,b,c,d;
    Section operator+(Section q) const {return {a+q.a,b+q.b,c+q.c,d+q.d};}
    Section operator*(double k) const {return {a*k,b*k,c*k,d*k};}
    double det() const {return a*d-b*c;}
};
using Rail=std::array<Section,3>;
Rail rail(const Feature& f,double inset) {
    auto ellipse=[&](double x,double y,double t){
        const double r=t*f.twist*pi/180.,s=std::sin(r),c=std::cos(r);
        x=x/2-inset;y=y/2-inset;
        return Section{x*c,-y*s,x*s,y*c};
    };
    auto base=ellipse(f.length,f.width,0),mid=ellipse(f.midX,f.midY,.5),top=ellipse(f.endX,f.endY,1);
    // Convert left, midpoint and right samples to quadratic Bernstein poles.
    return {base,mid*2+(base+top)*(-.5),top};
}
Section eval(const Rail& m,double t) {
    return m[0]*((1-t)*(1-t))+m[1]*(2*t*(1-t))+m[2]*(t*t);
}
Rail half(const Rail& m,bool right) {
    const auto mid=eval(m,.5);
    return right?Rail{mid,(m[1]+m[2])*.5,m[2]}:Rail{m[0],(m[0]+m[1])*.5,mid};
}

// Certificates are checked over whole intervals, not a few sampled heights.
// Products of Bernstein basis functions are nonnegative and sum to 1.
// Positive mixed determinants keep each ellipse from folding. A positive
// definite outer*outer^T - inner*inner^T orders the supports in every
// direction, preventing crossed walls even between the three stations.
bool safeSpan(const Rail& outer,const Rail& inner,bool hollow,int depth=0) {
    bool safe=true;
    for(int i=0;i<3;++i)for(int j=0;j<3;++j) {
        const auto p=outer[i],q=outer[j],u=inner[i],v=inner[j];
        if(!(p.a*q.d-p.b*q.c>1.e-6))safe=false;
        if(!hollow)continue;
        if(!(u.a*v.d-u.b*v.c>1.e-6))safe=false;
        const double xx=p.a*q.a+p.b*q.b-u.a*v.a-u.b*v.b;
        const double yy=p.c*q.c+p.d*q.d-u.c*v.c-u.d*v.d;
        const double xy=.5*(p.a*q.c+p.b*q.d+p.c*q.a+p.d*q.b
                           -u.a*v.c-u.b*v.d-u.c*v.a-u.d*v.b);
        if(!(xx>0 && xx*yy>xy*xy))safe=false;
    }
    if(safe)return true;
    if(depth>=12)return false;
    return safeSpan(half(outer,false),half(inner,false),hollow,depth+1)
        && safeSpan(half(outer,true),half(inner,true),hollow,depth+1);
}

// Four rational quadratic arcs form a complete circle. Their affine images
// sweep a single closed B-spline face with the seam on the local +X ray.
Handle(Geom_BSplineSurface) skin(const Feature& f,const Rail& rail) {
    TColgp_Array2OfPnt poles(1,9,1,3);
    TColStd_Array2OfReal weights(1,9,1,3);
    constexpr int x[]{1,1,0,-1,-1,-1,0,1,1};
    constexpr int y[]{0,1,1,1,0,-1,-1,-1,0};
    for(int j=0;j<3;++j) {
        const auto m=rail[j];
        for(int i=0;i<9;++i) {
            poles(i+1,j+1)=gp_Pnt(m.a*x[i]+m.b*y[i]+.5*j*f.shiftX,
                                  m.c*x[i]+m.d*y[i]+.5*j*f.shiftY,.5*j*f.height);
            weights(i+1,j+1)=i%2?std::sqrt(.5):1.;
        }
    }
    TColStd_Array1OfReal u(1,5),v(1,2);
    TColStd_Array1OfInteger mu(1,5),mv(1,2);
    for(int i=1;i<=5;++i){u(i)=i-1;mu(i)=i==1||i==5?3:2;}
    v(1)=0;v(2)=1;mv(1)=mv(2)=3;
    return new Geom_BSplineSurface(poles,weights,u,v,mu,mv,2,2);
}

TopoDS_Face endFace(const Handle(Geom_BSplineSurface)& outer,
                    const Handle(Geom_BSplineSurface)& inner,int end,double height) {
    auto loop=[end](const Handle(Geom_BSplineSurface)& s){
        return BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(s->VIso(end)).Edge()).Wire();
    };
    const gp_Pln plane(gp_Pnt(0,0,height*end),gp::DZ());
    BRepBuilderAPI_MakeFace face(plane,loop(outer),true);
    if(!inner.IsNull()){
        auto bore=loop(inner);
        bore.Reverse();
        face.Add(bore);
    }
    check(face.IsDone(),"Could not close the loft end.");
    auto result=face.Face();
    if(!end)result.Reverse();
    return result;
}
}

// Certify that the entire bounding box lies in the open passage wherever
// it crosses this loft. A failed bound proves nothing: use regular Booleans.
// This avoids an OCCT 7.9 Common failure on a short pin inside a twisted bore.
bool insidePassage(const Solid& duct,const Geometry& part) {
    if(!duct.passage)return false;
    const auto& f=*duct.passage;
    const auto inverse=duct.shape.Location().Transformation().Inverted();
    double lo=1,hi=0,radius=0;
    for(double x:{part.low.x,part.high.x})
        for(double y:{part.low.y,part.high.y})
            for(double z:{part.low.z,part.high.z}){
                const auto p=gp_Pnt(x,y,z).Transformed(inverse);
                const double t=p.Z()/f.height;
                lo=std::min(lo,t);hi=std::max(hi,t);
                // Distance from the line of section centres is the norm
                // of an affine map. Its maximum occurs at a box corner.
                radius=std::max(radius,std::hypot(p.X()-t*f.shiftX,p.Y()-t*f.shiftY));
            }
    lo=std::max(0.,lo);hi=std::min(1.,hi);
    if(hi<lo)return false;
    const auto m=rail(f,f.wall);
    const auto a=eval(m,lo),b=eval(m,hi);
    const Rail poles{a,eval(m,(lo+hi)*.5)*2+(a+b)*(-.5),b};
    // For every unit vector u, |M u| >= u^T M u. If the symmetric
    // part of each restricted Bernstein pole exceeds radius * I, so
    // does every convex combination, including all intervening sections.
    const double r=radius+1.e-4;
    for(auto p:poles){
        const double off=(p.b+p.c)*.5;
        if(!(p.a>r && (p.a-r)*(p.d-r)>off*off))return false;
    }
    return true;
}

Geometry loftBody(const Feature& f) {
    check(f.height>=.1 && f.height<=10000,"Loft height must be 0.1 to 10000 mm.");
    check(std::abs(f.shiftX)<=10000 && std::abs(f.shiftY)<=10000,"Loft offset exceeds 10000 mm.");
    check(std::abs(f.twist)<=60,"Use a loft twist between -60 and 60 degrees.");
    check(f.wall==0 || f.wall>=.01,"Choose a solid loft (wall = 0) or an inset of at least 0.01 mm.");
    for(double d:{f.length,f.width,f.midX,f.midY,f.endX,f.endY})
        check(d>=.1 && d<=10000 && d-2*f.wall>=.01,
              "Use 0.1 to 10000 mm diameters and leave room for the wall.");
    const bool hollow=f.wall>0;
    const auto outside=rail(f,0),inside=rail(f,f.wall);
    check(safeSpan(outside,inside,hollow),
          "Loft folds or a passage closes. Reduce twist or adjust middle diameters.");
    try {
        // Preserve the analytic cylinder when all three sections coincide
        // in plan. This also avoids a coincident seam in OCCT's B-spline
        // interference check on Windows when a coaxial pin is inspected.
        if(f.twist==0 && f.shiftX==0 && f.shiftY==0 && f.length==f.width &&
           f.midX==f.length && f.midY==f.length && f.endX==f.length && f.endY==f.length) {
            double r=f.length/2;
            auto shape=BRepPrimAPI_MakeCylinder(r,f.height).Shape();
            if(hollow){
                auto tool=BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0,0,-1),gp::DZ()),
                                                  r-f.wall,f.height+2).Shape();
                BRepAlgoAPI_Cut cut(shape,tool);
                check(cut.IsDone() && !cut.HasErrors(),"Could not create the cylindrical passage.");
                shape=cut.Shape();
            }
            auto g=measureShape(shape);
            check(g.solids==1,"Expected a single closed cylinder.");
            return g;
        }
        auto outer=skin(f,outside);
        Handle(Geom_BSplineSurface) inner;
        BRepBuilderAPI_Sewing stitch(1.e-6);
        stitch.Add(BRepBuilderAPI_MakeFace(outer,1.e-7).Face());
        if(hollow){
            inner=skin(f,inside);
            stitch.Add(BRepBuilderAPI_MakeFace(inner,1.e-7).Face().Reversed());
        }
        for(int end:{0,1})stitch.Add(endFace(outer,inner,end,f.height));
        stitch.Perform();
        const auto& shell=stitch.SewedShape();
        check(!shell.IsNull() && shell.ShapeType()==TopAbs_SHELL &&
              !stitch.NbFreeEdges() && !stitch.NbMultipleEdges(),"Loft did not produce one closed shell.");
        auto solid=BRepBuilderAPI_MakeSolid(TopoDS::Shell(shell)).Solid();
        check(BRepLib::OrientClosedSolid(solid),"Could not orient the loft.");
        auto g=measureShape(solid);
        if(hollow && solid.Location().IsIdentity())
            g.solid->passage=std::make_shared<const Feature>(f);
        // Boole's quadrature integrates the quartic section area exactly.
        constexpr int weights[]{7,32,12,32,7};
        double expected=0;
        for(int i=0;i<5;++i)expected+=weights[i]*(eval(outside,i*.25).det()-
                                                  (hollow?eval(inside,i*.25).det():0.));
        expected*=pi*f.height/90;
        check(g.solids==1 && expected>0 && std::abs(g.volume-expected)<1.e-8+1.e-5*expected,
              "Loft volume did not match the section dimensions.");
        return g;
    } catch(const Standard_Failure& e) {
        throw std::runtime_error(std::string("Loft construction failed. ")+
            (e.GetMessageString()?e.GetMessageString():"Adjust the section dimensions."));
    }
}
}
