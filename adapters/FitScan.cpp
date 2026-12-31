#include "FitScan.h"
#include "occt/Kernel.h"
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <tuple>

namespace zx {
namespace {
constexpr int faceLimit=16384,comparisonLimit=1000000,pairLimit=1024;
constexpr double parallelSin=1.e-8,diameterFraction=.25,offsetFraction=.1,minOverlap=1.e-7;
constexpr double turn=2*std::numbers::pi;
struct Band {
    int id,face;
    double diameter,halfLength;
    gp_XYZ center,axis;
};
struct Inventory {
    int faces=0,cylinders=0,skipped=0;
    std::vector<Band> holes,shafts;
};

bool fullBand(const TopoDS_Face& f,const BRepAdaptor_Surface& s,double length){
    // A cylinder's UV bounding box alone can hide a keyway or cross-drilling.
    // Accept a single complete band bounded by two circular rims and the seam.
    if(!(length>minOverlap&&std::isfinite(length))||
       std::abs(s.LastUParameter()-s.FirstUParameter()-turn)>parallelSin||
       (f.Orientation()!=TopAbs_FORWARD&&f.Orientation()!=TopAbs_REVERSED))return false;
    int rims=0,seams=0;
    for(TopExp_Explorer it(f,TopAbs_EDGE);it.More();it.Next()){
        const auto edge=TopoDS::Edge(it.Current());
        if(BRep_Tool::IsClosed(edge,f)){++seams;continue;}
        const BRepAdaptor_Curve curve(edge);
        if(curve.GetType()!=GeomAbs_Circle||
           std::abs(curve.LastParameter()-curve.FirstParameter()-turn)>parallelSin)return false;
        ++rims;
    }
    if(rims!=2||seams!=2)return false;
    GProp_GProps area;
    BRepGProp::SurfaceProperties(f,area);
    const double full=turn*length*s.Cylinder().Radius();
    return full>0&&std::isfinite(full)&&std::abs(area.Mass()-full)<=full*1.e-8;
}

void collect(Inventory& inventory,const Body& g,int id,bool holeRole,bool shaftRole){
    if(!g||!g->valid||!g->solid||g->solid->shape.IsNull()||g->faces<1)
        throw std::runtime_error("Choose valid solid components for fit analysis.");
    if(g->faces>faceLimit-inventory.faces)
        throw std::runtime_error("Fit scan supports up to 16384 faces. Restrict its component IDs.");
    int face=0;
    for(TopExp_Explorer it(g->solid->shape,TopAbs_FACE);it.More();it.Next()){
        ++face;
        const auto f=TopoDS::Face(it.Current());
        const BRepAdaptor_Surface surface(f);
        if(surface.GetType()!=GeomAbs_Cylinder)continue;
        ++inventory.cylinders;
        const auto length=surface.LastVParameter()-surface.FirstVParameter();
        if(!fullBand(f,surface,length)){++inventory.skipped;continue;}
        const auto c=surface.Cylinder();
        // Both the face orientation and the parameter frame determine
        // whether the material is inside or outside the cylinder.
        const bool inner=c.Position().Direct()==(f.Orientation()==TopAbs_REVERSED);
        if(inner?!holeRole:!shaftRole)continue;
        const auto axis=c.Axis().Direction().XYZ();
        const auto center=c.Location().XYZ()+axis*(surface.FirstVParameter()+length/2);
        if(!std::isfinite(center.SquareModulus()))
            throw std::runtime_error("Invalid cylinder location.");
        auto& bands=inner?inventory.holes:inventory.shafts;
        bands.push_back({id,face,c.Radius()*2,length/2,center,axis});
    }
    if(face!=g->faces)throw std::runtime_error("Inconsistent CAD face numbering.");
    inventory.faces+=face;
}

QJsonArray xyz(const gp_XYZ& p){return {p.X(),p.Y(),p.Z()};}
QJsonObject candidate(const Assembly& a,const Band& hole,const Band& shaft){
    const auto smaller=std::min(hole.diameter,shaft.diameter);
    const auto gap=hole.diameter-shaft.diameter;
    if(std::abs(gap)>diameterFraction*smaller||
       hole.axis.Crossed(shaft.axis).Modulus()>parallelSin)return {};
    // Project the finite shaft span onto the bore axis. In particular,
    // a matching cylinder on the other side of a shoulder must not count.
    const auto along=(shaft.center-hole.center).Dot(hole.axis);
    const auto cosine=hole.axis.Dot(shaft.axis);
    const auto half=shaft.halfLength*std::abs(cosine);
    const auto low=std::max(-hole.halfLength,along-half);
    const auto high=std::min(hole.halfLength,along+half);
    if(high-low<=minOverlap)return {};
    const auto middle=(low+high)/2;
    const auto h=hole.center+hole.axis*middle;
    const auto s=shaft.center+shaft.axis*((middle-along)/cosine);
    const auto offset=(s-h).Modulus();
    if(offset>offsetFraction*smaller)return {};
    return {{"holeId",hole.id},{"shaftId",shaft.id},{"holeFace",hole.face},{"shaftFace",shaft.face},
            {"holeName",a.parts.at(hole.id-1).name},{"shaftName",a.parts.at(shaft.id-1).name},
            {"holeDiameterMm",hole.diameter},{"shaftDiameterMm",shaft.diameter},
            {"axisOffsetMm",offset},{"overlapMm",high-low},{"axis",xyz(hole.axis)},
            {"holeCenter",xyz(h)},{"shaftCenter",xyz(s)},{"diametralMm",gap},{"radialMm",gap/2-offset}};
}
} // namespace

QJsonObject scanFits(const Assembly& a,const Build& b,int holeId,int shaftId){
    if(a.parts.size()!=b.world.size())throw std::runtime_error("Rebuild the assembly before scanning fits.");
    const auto count=int(a.parts.size());
    if(holeId<0||holeId>count||shaftId<0||shaftId>count||(holeId!=0&&holeId==shaftId))
        throw std::runtime_error("Use distinct existing component IDs or 0 for any component.");
    Inventory inventory;
    try{
        for(int id=1;id<=count;++id){
            const bool hole=!holeId||holeId==id,shaft=!shaftId||shaftId==id;
            if(hole||shaft)collect(inventory,b.world.at(id-1),id,hole,shaft);
        }
    }catch(const Standard_Failure&){
        throw std::runtime_error("The CAD kernel could not inspect the cylindrical faces.");
    }
    const auto comparisons=inventory.holes.size()*inventory.shafts.size();
    if(comparisons>comparisonLimit)
        throw std::runtime_error("Fit scan exceeds 1000000 comparisons. Restrict its component IDs.");
    std::vector<QJsonObject> matches;
    for(const auto& hole:inventory.holes)for(const auto& shaft:inventory.shafts){
        if(hole.id==shaft.id)continue;
        auto pair=candidate(a,hole,shaft);
        if(pair.isEmpty())continue;
        if(matches.size()>=pairLimit)
            throw std::runtime_error("Fit scan exceeds 1024 pairs. Restrict its component IDs.");
        matches.push_back(std::move(pair));
    }
    auto key=[](const QJsonObject& p){
        return std::tuple(p["holeId"].toInt(),p["shaftId"].toInt(),
                          p["holeFace"].toInt(),p["shaftFace"].toInt());
    };
    std::sort(matches.begin(),matches.end(),[&](const auto& x,const auto& y){return key(x)<key(y);});
    QJsonArray rows;
    for(const auto& p:matches)rows.append(p);
    return {{"pairs",rows},{"pairCount",int(rows.size())},{"facesScanned",inventory.faces},
            {"cylinderFaces",inventory.cylinders},{"skippedCylinders",inventory.skipped},
            {"holeFaces",int(inventory.holes.size())},{"shaftFaces",int(inventory.shafts.size())},
            {"comparisons",int(comparisons)},{"parallelSinLimit",parallelSin},
            {"maxDiameterDifferenceFraction",diameterFraction},{"maxOffsetFraction",offsetFraction},
            {"minOverlapMm",minOverlap}};
}
} // namespace zx
