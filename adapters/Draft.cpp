#include "Draft.h"
#include "occt/Kernel.h"

#include <BRepAdaptor_Surface.hxx>
#include <BRep_Tool.hxx>
#include <Poly_Triangulation.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace zx {
namespace {
constexpr int meshLimit = 1'000'000;
constexpr int leafSize = 8;
constexpr double infinity = std::numeric_limits<double>::infinity();

Vec sub(Vec a, Vec b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
Vec divide(Vec a, double s) { return {a.x/s,a.y/s,a.z/s}; }
Vec cross(Vec a, Vec b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
double dot(Vec a, Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
double coord(Vec p, int i) { return i==0?p.x:i==1?p.y:p.z; }
int largest(Vec v) {
    return v.x>=v.y && v.x>=v.z ? 0 : v.y>=v.z ? 1 : 2;
}
Vec absolute(Vec p) { return {std::abs(p.x), std::abs(p.y), std::abs(p.z)}; }
bool finite(Vec v) { return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z); }
Vec normalized(Vec p) {
    const auto a=absolute(p);
    const double scale=std::max({a.x,a.y,a.z});
    if(!finite(p)||scale==0)
        throw std::runtime_error("Specify a finite, nonzero pull direction.");
    // Scale first so any finite nonzero input direction can be normalized.
    const Vec u=divide(p,scale);
    return divide(u,std::sqrt(dot(u,u)));
}
Vec center(const Triangle& t) {
    const auto b=sub(t.b,t.a),c=sub(t.c,t.a);
    return {t.a.x+(b.x+c.x)/3, t.a.y+(b.y+c.y)/3, t.a.z+(b.z+c.z)/3};
}

struct Box {
    Vec low{infinity,infinity,infinity}, high{-infinity,-infinity,-infinity};
    void include(Vec p) {
        low={std::min(low.x,p.x), std::min(low.y,p.y), std::min(low.z,p.z)};
        high={std::max(high.x,p.x), std::max(high.y,p.y), std::max(high.z,p.z)};
    }
};

// All rays are parallel. Shear onto the plane transverse to the strongest
// component, using that component for signed distance. Evaluate relative to
// each origin to retain precision when the part is far from world zero.
struct Projection {
    int x,y,z;
    double sx,sy,sz;
    explicit Projection(Vec direction) {
        z=largest(absolute(direction));
        x=(z+1)%3; y=(z+2)%3;
        sz=1/coord(direction,z);
        sx=coord(direction,x)*sz;
        sy=coord(direction,y)*sz;
    }
    Vec operator()(Vec v) const {
        const double w=coord(v,z);
        return {coord(v,x)-sx*w,coord(v,y)-sy*w,sz*w};
    }
    double hit(const Triangle& t, Vec origin) const {
        const auto a=(*this)(sub(t.a,origin)), b=(*this)(sub(t.b,origin)), c=(*this)(sub(t.c,origin));
        // Edge functions include boundary hits. A ray through the shared
        // diagonal of a planar face must not leak between adjacent triangles.
        const double u=b.x*c.y-b.y*c.x, v=c.x*a.y-c.y*a.x, w=a.x*b.y-a.y*b.x;
        if((u<0 || v<0 || w<0) && (u>0 || v>0 || w>0)) return 0;
        const double det=u+v+w;
        if(det==0) return 0; // parallel, no transverse crossing
        return (u*a.z+v*b.z+w*c.z)/det;
    }
};

struct Node {
    Box box;
    int first, end, left=-1, right=-1;
};

class PullIndex {
    const std::vector<Triangle>& mesh;
    const Vec direction;
    const Projection project;
    std::vector<int> order;
    std::vector<Node> nodes;
    double epsilon=0;
    // Bound the pathological case of huge stacks of overlapping AABBs.
    // Abort the whole study rather than reporting unchecked facets as clear.
    std::int64_t remaining=160'000'000;
    int buildNode(int first,int end) {
        Node node{{},first,end};
        Box centers;
        for(int i=first;i<end;++i) {
            const auto& t=mesh[order[i]];
            node.box.include(t.a); node.box.include(t.b); node.box.include(t.c);
            centers.include(center(t));
        }
        const int index=int(nodes.size());
        nodes.push_back(node);
        if(end-first>leafSize) {
            const int axis=largest(sub(centers.high,centers.low)), mid=first+(end-first)/2;
            std::nth_element(order.begin()+first,order.begin()+mid,order.begin()+end,
                [&](int a,int b) {
                    const double u=coord(center(mesh[a]),axis), v=coord(center(mesh[b]),axis);
                    return u==v ? a<b : u<v;
                });
            const int left=buildNode(first,mid),right=buildNode(mid,end);
            nodes[index].left=left; nodes[index].right=right;
        }
        return index;
    }

    struct Ray {
        Vec origin;
        int source,sign;
        double distance=infinity;
        int face=0;
    };

    double entry(const Box& box,const Ray& ray) const {
        double near=epsilon, far=ray.distance;
        for(int axis=0;axis<3;++axis) {
            const double p=coord(ray.origin,axis), d=coord(direction,axis)*ray.sign;
            const double lo=coord(box.low,axis)-p-epsilon, hi=coord(box.high,axis)-p+epsilon;
            if(d==0) {
                if(lo>0 || hi<0) return infinity;
            } else {
                near=std::max(near,(d>0 ? lo : hi)/d);
                far=std::min(far,(d>0 ? hi : lo)/d);
                if(far<near) return infinity;
            }
        }
        return near;
    }

    void trace(int id,Ray& ray) {
        const auto& node=nodes[id];
        remaining-=node.left<0 ? 1+node.end-node.first : 1;
        if(remaining<0)
            throw std::runtime_error("Draft ray budget exceeded. Simplify the component and try again.");
        if(node.left<0) {
            for(int i=node.first;i<node.end;++i) {
                const int target=order[i];
                if(target==ray.source) continue; // the rest of a curved face can obstruct itself
                const auto& t=mesh[target];
                const double distance=ray.sign*project.hit(t,ray.origin);
                if(distance>epsilon && (distance<ray.distance ||
                   (distance==ray.distance && t.face<ray.face))) {
                    ray.distance=distance; ray.face=t.face;
                }
            }
            return;
        }
        int first=node.left,second=node.right;
        double a=entry(nodes[first].box,ray), b=entry(nodes[second].box,ray);
        if(a>b) { std::swap(a,b); std::swap(first,second); }
        if(a==infinity) return;
        trace(first,ray);
        if(b<infinity && b<=ray.distance) trace(second,ray);
    }
public:
    PullIndex(const std::vector<Triangle>& triangles,Vec unit)
        :mesh(triangles),direction(unit),project(unit),order(mesh.size()) {
        std::iota(order.begin(),order.end(),0);
        nodes.reserve(4*mesh.size()/leafSize+1);
        buildNode(0,int(order.size()));
        const auto& box=nodes[0].box;
        const Vec extent=sub(box.high,box.low);
        const auto a=absolute(box.low), b=absolute(box.high);
        const double coordinateScale=std::max({a.x,a.y,a.z,b.x,b.y,b.z});
        epsilon=std::max(1e-10*std::max({extent.x,extent.y,extent.z}),
                         32*std::numeric_limits<double>::epsilon()*coordinateScale);
    }
    int blocker(int i,bool positive) {
        Ray ray{center(mesh[i]),i,positive?1:-1};
        trace(0,ray);
        return ray.face;
    }
};

double angleDegrees(double sine) {
    return std::asin(std::clamp(sine,-1.,1.))*180/std::numbers::pi;
}

bool samePoint(const gp_Pnt& p, Vec q) {
    // Moved B-reps may combine two locations before transforming the node,
    // while placed() transforms the display vertices one placement at a time.
    const Vec r{p.X(),p.Y(),p.Z()};
    const auto v=absolute(r), diff=absolute(sub(q,r));
    const double tolerance=1e-9+64*std::numeric_limits<double>::epsilon()*std::max({v.x,v.y,v.z});
    return finite(r) && std::max({diff.x,diff.y,diff.z})<=tolerance;
}

// Follow meshForDisplay's face traversal, winding and pole omission exactly.
// Angles start as NaN. Only a verified UV triangle may replace that sentinel.
// This also protects imported meshes with stale or missing triangulations.
void sampleFace(const TopoDS_Face& face,const Geometry& g,std::size_t first,std::size_t end,
                DraftAnalysis& result) {
    TopLoc_Location loc;
    const auto mesh=BRep_Tool::Triangulation(face,loc);
    if(mesh.IsNull() || !mesh->HasUVNodes())return;
    BRepAdaptor_Surface surface(face,false);
    const auto node=[&](int i){return mesh->Node(i).Transformed(loc.Transformation());};
    const bool reversed=(face.Orientation()==TopAbs_REVERSED)!=bool(loc.Transformation().IsNegative());
    std::size_t sample=first;
    for(int i=1;i<=mesh->NbTriangles()&&sample<end;++i) {
        int a,b,c;
        mesh->Triangle(i).Get(a,b,c);
        if(reversed)std::swap(b,c);
        const auto pa=node(a),pb=node(b),pc=node(c);
        const auto chord=gp_Vec(pa,pb).Crossed(gp_Vec(pa,pc));
        if(chord.SquareMagnitude()==0)continue;
        const auto& t=g.triangles[sample];
        if(!samePoint(pa,t.a)||!samePoint(pb,t.b)||!samePoint(pc,t.c))return;
        auto& facet=result.facets[sample++];
        try {
            const auto uv=(mesh->UVNode(a).XY()+mesh->UVNode(b).XY()+mesh->UVNode(c).XY())/3.;
            gp_Pnt point;
            gp_Vec du,dv;
            surface.D1(uv.X(),uv.Y(),point,du,dv);
            const auto n=du.Crossed(dv);
            const double length=n.Magnitude();
            if(!std::isfinite(length)||!(length>1e-12*du.Magnitude()*dv.Magnitude()))continue;
            // D1 follows the surface parameterization, even on reversed inner
            // faces. Orient to the outward winding and reject inconsistent UVs.
            const double alignment=n.Dot(chord)/(length*chord.Magnitude());
            if(!std::isfinite(alignment)||std::abs(alignment)<.5)continue;
            const auto outward=divide({n.X(),n.Y(),n.Z()},std::copysign(length,alignment));
            facet.angle=angleDegrees(dot(outward,result.direction));
        }catch(const Standard_Failure&){ /* singular or non-differentiable UV */ }
    }
}

void sampleAngles(const Geometry& g,DraftAnalysis& result) {
    for(auto& f:result.facets)f.angle=std::numeric_limits<double>::quiet_NaN();
    if(!g.valid||!g.solid||g.solid->shape.IsNull())return;
    std::size_t end=0;
    int id=0;
    try {
        for(TopExp_Explorer it(g.solid->shape,TopAbs_FACE);it.More() && id<g.faces;it.Next()){
            const auto first=end;
            ++id;
            while(end<g.triangles.size() && g.triangles[end].face==id)++end;
            if(first==end)continue;
            try {
                sampleFace(TopoDS::Face(it.Current()),g,first,end,result);
            }catch(const Standard_Failure&){ /* use facets on the remainder of this face */ }
        }
    }catch(const Standard_Failure&){ /* remaining faces keep the mesh fallback */ }
}

void accumulate(DraftStats& stats,double area,const DraftFacet& facet) {
    ++stats.count;
    if(!stats.sampleBlocker)stats.sampleBlocker=facet.blocker;
    stats.area+=area;
    stats.areas[static_cast<int>(facet.kind)]+=area;
    stats.minAngle=std::min(stats.minAngle,facet.angle);
    stats.maxAngle=std::max(stats.maxAngle,facet.angle);
}
} // namespace

DraftAnalysis analyzeDraft(const Geometry& g,Vec direction,double threshold) {
    if(!std::isfinite(threshold)||threshold<0||threshold>45)
        throw std::runtime_error("Draft threshold must be between 0 and 45 degrees.");
    if(g.triangles.empty() || g.triangles.size()>meshLimit || g.faces<1 || g.faces>meshLimit)
        throw std::runtime_error("Choose a component with 1 to 1,000,000 triangles and faces.");
    DraftAnalysis result;
    result.direction=normalized(direction);
    result.threshold=threshold;
    for(const auto& t:g.triangles) {
        if(t.face<1 || t.face>g.faces || !finite(t.a)||!finite(t.b)||!finite(t.c))
            throw std::runtime_error("Invalid face number or vertex in draft mesh.");
        for(auto p:{t.a,t.b,t.c}) {
            const auto q=absolute(p);
            if(std::max({q.x,q.y,q.z})>1e90)
                throw std::runtime_error("Draft mesh coordinates are out of range.");
        }
    }
    const auto& mesh=g.triangles;
    PullIndex index(mesh,result.direction);
    result.faces.resize(g.faces);
    result.facets.resize(mesh.size());
    sampleAngles(g,result);
    for(int i=0;i<int(mesh.size());++i) {
        const auto& t=mesh[i];
        // Surface normals refine draft angles. Area and exit rays still
        // refer to the displayed triangle, including after rigid placement.
        const auto n=cross(sub(t.b,t.a),sub(t.c,t.a));
        const double length=std::hypot(n.x,n.y,n.z);
        if(!(length/2>0) || !std::isfinite(length))
            throw std::runtime_error("Degenerate triangle in draft mesh.");
        auto& facet=result.facets[i];
        const double sine=dot(divide(n,length),result.direction);
        // A tangent or inward ray starting at a mesh centroid could pick the
        // opposite wall of its own solid, creating a false obstruction.
        if(!std::isfinite(facet.angle) ||
           (std::abs(facet.angle)>threshold+1e-9 && facet.angle*sine<=0)) {
            facet.angle=angleDegrees(sine);
            ++result.facetNormalCount;
        }
        if(std::abs(facet.angle)>threshold+1e-9) {
            facet.blocker=index.blocker(i,facet.angle>0);
            facet.kind=facet.blocker ? DraftClass::Blocked :
                       facet.angle>0 ? DraftClass::Positive : DraftClass::Negative;
        }
        accumulate(result.total,length/2,facet);
        accumulate(result.faces[t.face-1],length/2,facet);
    }
    return result;
}
} // namespace zx
