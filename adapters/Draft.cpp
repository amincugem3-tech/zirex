#include "Draft.h"
#include "SurfaceSampling.h"
#include <numbers>

namespace zx {
namespace {
using namespace sampling;
Vec normalized(Vec p) {
    const auto a=absolute(p);
    const double scale=std::max({a.x,a.y,a.z});
    if(!finite(p)||scale==0)
        throw std::runtime_error("Specify a finite, nonzero pull direction.");
    // Scale first so any finite nonzero input direction can be normalized.
    const Vec u=divide(p,scale);
    return divide(u,std::sqrt(dot(u,u)));
}
double angleDegrees(double sine) {
    return std::asin(std::clamp(sine,-1.,1.))*180/std::numbers::pi;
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
    validateMesh(g);
    DraftAnalysis result;
    result.direction=normalized(direction);
    result.threshold=threshold;
    const auto& mesh=g.triangles;
    RayIndex index(mesh);
    result.faces.resize(g.faces);
    result.facets.resize(mesh.size());
    const auto normals=surfaceNormals(g);
    for(int i=0;i<int(mesh.size());++i) {
        const auto& t=mesh[i];
        const auto [chord,area]=facetGeometry(t);
        auto& facet=result.facets[i];
        const double sine=dot(chord,result.direction);
        const auto n=normals[i];
        facet.angle=angleDegrees(dot(n,result.direction));
        // A tangent or inward ray starting at a mesh centroid could pick the
        // opposite wall of its own solid, creating a false obstruction.
        if(dot(n,n)==0 || !std::isfinite(facet.angle) ||
           (std::abs(facet.angle)>threshold+1e-9 && facet.angle*sine<=0)) {
            facet.angle=angleDegrees(sine);
            ++result.facetNormalCount;
        }
        if(std::abs(facet.angle)>threshold+1e-9) {
            const auto d=facet.angle>0?result.direction:sub({},result.direction);
            const auto hit=index.firstHit(i,d);
            if(hit.triangle>=0)facet.blocker=mesh[hit.triangle].face;
            facet.kind=facet.blocker ? DraftClass::Blocked :
                       facet.angle>0 ? DraftClass::Positive : DraftClass::Negative;
        }
        accumulate(result.total,area,facet);
        accumulate(result.faces[t.face-1],area,facet);
    }
    return result;
}
} // namespace zx
