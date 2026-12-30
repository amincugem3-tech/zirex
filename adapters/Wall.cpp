#include "Wall.h"
#include "SurfaceSampling.h"
#include <numbers>

namespace zx {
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
    if(a.samples.size()!=g.triangles.size()||int(a.faces.size())!=g.faces)
        throw std::runtime_error("Wall measurements do not match this mesh.");
    for(size_t i=0;i<a.samples.size();++i) {
        const auto& s=a.samples[i];
        const auto& t=g.triangles[i];
        const auto p=center(t);
        if(p.x!=s.from.x||p.y!=s.from.y||p.z!=s.from.z||
           s.opposite<0||s.opposite>g.faces||
           (s.opposite&&(!std::isfinite(s.distance)||s.distance<=0)))
            throw std::runtime_error("Recalculate the wall measurements for this geometry.");
    }
    reduce(a,g,lower,upper);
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
