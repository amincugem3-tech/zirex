#include "Wall.h"
#include "SurfaceSampling.h"
#include <numbers>

namespace zx {
// Surface origins are on the parametric face, so their positions cannot double
// as mesh identity checks. Keep the bounded input mesh for reclassification.
struct WallSurfaceSource {
    std::shared_ptr<const Solid> solid;
    std::vector<Triangle> mesh;

    bool matches(const Geometry& g)const {
        if(!g.valid||solid!=g.solid||mesh.size()!=g.triangles.size())return false;
        const auto same=[](Vec a,Vec b){return a.x==b.x&&a.y==b.y&&a.z==b.z;};
        for(std::size_t i=0;i<mesh.size();++i) {
            const auto& a=mesh[i];
            const auto& b=g.triangles[i];
            if(a.face!=b.face||!same(a.a,b.a)||!same(a.b,b.b)||!same(a.c,b.c))return false;
        }
        return true;
    }
};
namespace sampling {
void traceSurfaceWall(const Geometry&,std::vector<WallSample>&);
}
namespace {
using namespace sampling;

void checkLimits(double lower,double upper) {
    if(!std::isfinite(lower)||!std::isfinite(upper)||lower<=0||upper<=lower||upper>100000)
        throw std::runtime_error("Specify 0 < minimum < maximum <= 100000 mm.");
}

WallClass classify(const WallSample& s,double lower,double upper) {
    if(!s.opposite)return WallClass::Unresolved;
    // The thresholds include equality. Allow for roundoff in both length and
    // subtraction of large, translated world coordinates.
    const auto p=absolute(s.from);
    const double tolerance=1e-10*std::max(1.,s.distance)+
        32*std::numeric_limits<double>::epsilon()*std::max({p.x,p.y,p.z});
    if(s.distance<lower-tolerance)return WallClass::Thin;
    if(s.distance>upper+tolerance)return WallClass::Thick;
    return WallClass::InRange;
}

void accumulate(WallStats& stats,double area,const WallSample& sample,int index) {
    ++stats.count;
    stats.area+=area;
    stats.areas[static_cast<int>(sample.kind)]+=area;
    if(sample.kind==WallClass::Unresolved)return;
    ++stats.measured;
    stats.weightedSum+=sample.distance*area;
    if(stats.thinnest<0||sample.distance<stats.minMm) {
        stats.minMm=sample.distance;
        stats.thinnest=index;
    }
    stats.maxMm=std::max(stats.maxMm,sample.distance);
}

void reduce(WallAnalysis& a,const Geometry& g,double lower,double upper) {
    a.lower=lower; a.upper=upper;
    a.total={};
    a.faces.assign(g.faces,WallStats{});
    for(int i=0;i<int(a.samples.size());++i) {
        const auto& t=g.triangles[i];
        const double area=facetGeometry(t).second;
        auto& sample=a.samples[i];
        sample.kind=classify(sample,lower,upper);
        accumulate(a.total,area,sample,i);
        accumulate(a.faces[t.face-1],area,sample,i);
    }
}
} // namespace

void reclassifyWall(WallAnalysis& a,const Geometry& g,double lower,double upper) {
    checkLimits(lower,upper);
    validateMesh(g);
    if(a.samples.size()!=g.triangles.size()||int(a.faces.size())!=g.faces||
       (a.surface&&(!a.source||!a.source->matches(g))))
        throw std::runtime_error("Wall measurements do not match this mesh.");
    for(size_t i=0;i<a.samples.size();++i) {
        const auto& s=a.samples[i];
        const auto& t=g.triangles[i];
        const auto p=center(t);
        if((!a.surface&&(p.x!=s.from.x||p.y!=s.from.y||p.z!=s.from.z))||
           s.opposite<0||s.opposite>g.faces||
           (s.opposite&&(!std::isfinite(s.distance)||s.distance<=0)))
            throw std::runtime_error("Recalculate the wall measurements for this geometry.");
    }
    reduce(a,g,lower,upper);
}

WallAnalysis analyzeSurfaceWall(const Geometry& g,double lower,double upper) {
    checkLimits(lower,upper);
    validateMesh(g);
    if(!g.valid||!g.solid||g.solid->shape.IsNull())
        throw std::runtime_error("Select a valid CAD solid for surface measurements.");
    if(g.triangles.size()>25000||g.triangles.size()*g.faces>2000000)
        throw std::runtime_error("Surface measurement supports 25,000 samples and two million sample-face pairs. Use mesh mode for larger parts.");
    WallAnalysis result;
    result.surface=true;
    result.source=std::make_shared<WallSurfaceSource>(g.solid,g.triangles);
    result.samples.resize(g.triangles.size());
    sampling::traceSurfaceWall(g,result.samples);
    reduce(result,g,lower,upper);
    return result;
}

WallAnalysis analyzeWall(const Geometry& g,double lower,double upper) {
    checkLimits(lower,upper);
    validateMesh(g);
    const auto& mesh=g.triangles;
    RayIndex index(mesh);
    WallAnalysis result;
    result.samples.resize(mesh.size());
    auto normals=surfaceNormals(g);
    for(size_t i=0;i<mesh.size();++i) {
        const auto chord=facetGeometry(mesh[i]).first;
        if(!finite(normals[i])||dot(normals[i],chord)<.5) {
            normals[i]=chord;
            ++result.facetNormalCount;
        }
    }
    for(int i=0;i<int(mesh.size());++i) {
        auto& sample=result.samples[i];
        sample.from=center(mesh[i]);
        const auto inward=sub({},normals[i]);
        const auto hit=index.firstHit(i,inward);
        if(hit.triangle<0)continue;
        // Never skip an oblique exit to accept a more distant, parallel wall.
        // On a thin rib this would count air between separate sections as solid.
        const auto& target=mesh[hit.triangle];
        const auto chord=cross(sub(target.b,target.a),sub(target.c,target.a));
        if(dot(chord,inward)<=0 ||
           dot(normals[hit.triangle],inward)<std::numbers::sqrt2/2-1e-12)continue;
        sample.distance=hit.distance;
        sample.opposite=target.face;
        sample.to={sample.from.x+inward.x*hit.distance, sample.from.y+inward.y*hit.distance,
                   sample.from.z+inward.z*hit.distance};
    }
    reduce(result,g,lower,upper);
    return result;
}
} // namespace zx
