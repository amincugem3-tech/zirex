#include "Wall.h"
#include "SurfaceSampling.h"

#include <BRepBndLib.hxx>
#include <IntCurvesFace_Intersector.hxx>
#include <Precision.hxx>
#include <gp_Lin.hxx>
#include <numbers>

namespace zx::sampling {
namespace {

// One reusable intersector per trimmed face. Bounds are computed on the CAD
// surface rather than its display triangles, which can miss a curved bulge.
struct Surface {
    IntCurvesFace_Intersector intersector;
    BRepAdaptor_Surface adaptor;
    Box box;
    explicit Surface(const TopoDS_Face& f)
        :intersector(f,Precision::Confusion()),adaptor(f,false) {
        Bnd_Box bounds;
        BRepBndLib::Add(f,bounds,false);
        if(!bounds.IsVoid()&&!bounds.IsOpen()){
            bounds.Enlarge(Precision::Confusion());
            bounds.Get(box.low.x,box.low.y,box.low.z,box.high.x,box.high.y,box.high.z);
        }
    }

    bool outside(Vec from,Vec direction,double end)const{
        if(box.low.x>box.high.x)return false;
        double start=0;
        for(int i=0;i<3;i++){
            const double d=coord(direction,i),x=coord(from,i);
            const double a=coord(box.low,i)-x,b=coord(box.high,i)-x;
            if(d==0){
                if(a>0||b<0)return true;
            }else{
                start=std::max(start,(d>0?a:b)/d);
                end=std::min(end,(d>0?b:a)/d);
                if(start>end)return true;
            }
        }
        return false;
    }

    bool exits(int k,const gp_Dir& dir)const{
        if(intersector.State(k)!=TopAbs_IN)return false;
        gp_Pnt p;
        gp_Vec du,dv;
        adaptor.D1(intersector.UParameter(k),intersector.VParameter(k),p,du,dv);
        auto n=du.Crossed(dv);
        if(intersector.Face().Orientation()==TopAbs_REVERSED)n.Reverse();
        const double magnitude=n.Magnitude();
        return magnitude>1e-12*du.Magnitude()*dv.Magnitude()&&
               n.Dot(gp_Vec(dir))>=magnitude*(std::numbers::sqrt2/2-1e-12);
    }
};
using Surfaces=std::vector<std::unique_ptr<Surface>>;

void cast(Surfaces& surfaces,int face,const SurfaceOrigin& origin,Vec normal,WallSample& result) {
    if(!finite(normal)||!finite(origin.point)||dot(normal,normal)<.99)return;
    const auto& source=*surfaces[face-1];
    if(source.intersector.ClassifyUVPoint({origin.u,origin.v})!=TopAbs_IN)return;
    const auto from=origin.point;
    result.from=from;
    const auto inward=sub({},normal);
    const gp_Lin ray(gp_Pnt(from.x,from.y,from.z),gp_Dir(inward.x,inward.y,inward.z));
    const double eps=Precision::Confusion();
    double nearest=RealLast();
    int target=0,point=0;
    bool tied=false;
    for(int id=1;id<=int(surfaces.size());++id){
        auto& surface=*surfaces[id-1];
        if(surface.outside(from,inward,nearest+eps))continue;
        auto& scan=surface.intersector;
        scan.Perform(ray,-eps,nearest+eps);
        if(!scan.IsDone())return;
        for(int k=1;k<=scan.NbPnt();k++){
            const auto t=scan.WParameter(k);
            if(!std::isfinite(t))return;
            if(t<=eps){
                if(id!=face&&t>=-eps)return;
                continue;
            }
            if(t<nearest-eps){
                nearest=t;target=id;point=k;tied=false;
            }else if(std::abs(t-nearest)<=eps)tied=true;
        }
    }
    // Never see through a grazing hit, a seam ambiguity or a nearer obstacle.
    if(!target||tied||!surfaces[target-1]->exits(point,ray.Direction()))return;
    const auto& hit=surfaces[target-1]->intersector.Pnt(point);
    const Vec to{hit.X(),hit.Y(),hit.Z()};
    if(!finite(to))return;
    result.to=to;
    result.distance=nearest;
    result.opposite=target;
}
} // namespace

void traceSurfaceWall(const Geometry& g,std::vector<WallSample>& samples) {
    Surfaces surfaces;
    try{
        for(TopExp_Explorer it(g.solid->shape,TopAbs_FACE);it.More();it.Next())
            surfaces.push_back(std::make_unique<Surface>(TopoDS::Face(it.Current())));
    }catch(const Standard_Failure&){
        throw std::runtime_error("Cannot prepare the trimmed CAD surfaces of this part.");
    }
    if(int(surfaces.size())!=g.faces)
        throw std::runtime_error("The CAD surfaces do not match the display mesh.");
    std::vector<SurfaceOrigin> origins;
    const auto normals=surfaceNormals(g,&origins);
    for(std::size_t i=0;i<samples.size();++i){
        try {
            cast(surfaces,g.triangles[i].face,origins[i],normals[i],samples[i]);
        }catch(const Standard_Failure&){
            // A failed intersection leaves the whole ray unresolved.
        }
    }
}
} // namespace zx::sampling
