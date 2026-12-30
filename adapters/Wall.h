#pragma once
#include "ports/Geometry.h"
#include <QJsonObject>
#include <QString>
#include <array>
namespace zx {
// One inward ray per triangle. Mesh mode starts at the facet centre,
// CAD mode at the surface point corresponding to the UV centroid.
// Accept the first wall only if its normal faces sufficiently far away.
enum class WallClass { Thin, InRange, Thick, Unresolved };
struct WallSample {
    double distance=0;
    int opposite=0; // one-based face on this body, zero if unresolved
    WallClass kind=WallClass::Unresolved;
    Vec from,to;
};
struct WallStats {
    int count=0, measured=0;
    double area=0, minMm=0, maxMm=0, weightedSum=0;
    int thinnest=-1; // index in WallAnalysis.samples
    std::array<double,4> areas{}; // by WallClass in mm²
};
struct WallSurfaceSource;
struct WallAnalysis {
    double lower=0, upper=0;
    WallStats total;
    std::vector<WallStats> faces;
    std::vector<WallSample> samples;
    int facetNormalCount=0;
    std::shared_ptr<const WallSurfaceSource> source;
    bool surface=false;
};
// Reuse measured rays only with their original, unchanged geometry.
void reclassifyWall(WallAnalysis& analysis,const Geometry& g,double lower,double upper);
WallAnalysis analyzeWall(const Geometry& g,double lower,double upper);
// Use trimmed CAD surfaces for both endpoints. Area weights remain mesh estimates.
WallAnalysis analyzeSurfaceWall(const Geometry& g,double lower,double upper);
QJsonObject wallReport(const WallAnalysis&,int id,const QString& name,bool includeFaces=true);
QJsonObject wallFace(const WallAnalysis&,int face);
void exportWall(const WallAnalysis&,int id,const QString& name,const QString& path);
}
