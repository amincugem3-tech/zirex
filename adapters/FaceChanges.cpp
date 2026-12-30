#include "FaceChanges.h"
#include "Caliper.h"
#include "occt/Kernel.h"
#include <BRepAdaptor_Surface.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace zx {
namespace {
constexpr double resolutionMm=1.e-7;
constexpr double parallelSin=1.e-8;

void validateTolerance(double t){
    if(!(t>=0&&t<=1.e8))throw std::runtime_error("Use a revision tolerance from 0 to 100000000 mm.");
}

struct Face {
    int id;
    double size; // square root of trimmed area
    gp_XYZ center, direction, axisPoint;
    double diameter=0;
    bool inner=false;
    bool cylinder() const{return diameter!=0;}
};

gp_XYZ point(QJsonValue v){
    const auto p=v.toArray();
    return {p.at(0).toDouble(),p.at(1).toDouble(),p.at(2).toDouble()};
}

std::vector<Face> surfaces(const Geometry& g){
    if(!g.valid||!g.solid||g.solid->shape.IsNull()||g.faces<1||g.faces>faceChangeLimit)
        throw std::runtime_error("Choose a CAD component with 1 to 2048 faces.");
    std::vector<Face> result;
    int id=0;
    for(TopExp_Explorer it(g.solid->shape,TopAbs_FACE);it.More();it.Next()){
        ++id;
        const auto f=TopoDS::Face(it.Current());
        const BRepAdaptor_Surface surface(f);
        const bool cylinder=surface.GetType()==GeomAbs_Cylinder;
        if(!cylinder&&surface.GetType()!=GeomAbs_Plane)continue;
        const auto d=describeFace(g,id);
        Face face{id,std::sqrt(d["areaMm2"].toDouble()),point(d["center"]),
                  point(d[cylinder?"axis":"normal"]),{}};
        if(cylinder){
            // A hole and a boss may be coaxial and even have the same diameter.
            // Account for both parameter-frame handedness and face orientation.
            face.inner=surface.Cylinder().Position().Direct()==(f.Orientation()==TopAbs_REVERSED);
            face.diameter=d["diameterMm"].toDouble();
            const auto origin=point(d["axisPoint"]);
            // STEP may locate the axis origin arbitrarily far along the axis.
            face.axisPoint=origin+face.direction*(face.center-origin).Dot(face.direction);
        }
        result.push_back(face);
    }
    if(id!=g.faces)throw std::runtime_error("Revision face numbering is inconsistent.");
    return result;
}

double offset(const Face& a,const Face& b){
    return (b.axisPoint-a.axisPoint).Crossed(a.direction).Modulus();
}

// Scores have units of mm. Matching is local, independent of the inspection
// tolerance. Reject large changes of scale, remote surfaces and rotated axes.
double score(const Face& a,const Face& b){
    if(a.cylinder()!=b.cylinder()||a.inner!=b.inner||
       a.direction.Crossed(b.direction).Modulus()>parallelSin||
       std::max(a.size,b.size)>2*std::min(a.size,b.size))return -1;
    const auto distance=(b.center-a.center).Modulus();
    if(distance>2*std::min(a.size,b.size))return -1;
    double cost=distance+std::abs(a.size-b.size);
    if(a.cylinder()){
        const auto shift=offset(a,b);
        const auto smaller=std::min(a.diameter,b.diameter);
        if(shift>smaller||std::max(a.diameter,b.diameter)>2*smaller)return -1;
        cost+=shift+std::abs(a.diameter-b.diameter)/2;
    }else if(a.direction.Dot(b.direction)<0)return -1;
    return cost;
}

struct Choice {
    int index=-1;
    double best=std::numeric_limits<double>::infinity(), runnerUp=best;
    void consider(int other,double cost){
        if(cost<best){
            runnerUp=best;
            best=cost;
            index=other;
        }else runnerUp=std::min(runnerUp,cost);
    }
    bool clear() const{return index>=0&&runnerUp>1.25*best+resolutionMm;}
};

double magnitude(const QJsonObject& row){
    return std::max(std::abs(row["deltaMm"].toDouble()),row["offsetMm"].toDouble());
}

QJsonObject dimensions(const Face& a,const Face& b){
    const auto before=a.cylinder()?a.diameter:a.center.Dot(a.direction);
    const auto after=a.cylinder()?b.diameter:b.center.Dot(a.direction);
    const auto movement=a.cylinder()?offset(a,b):0.;
    const auto delta=after-before;
    if(!std::isfinite(delta)||!std::isfinite(movement))
        throw std::runtime_error("Non-finite revision measurement.");
    QJsonObject row{{"beforeFace",a.id},{"afterFace",b.id},{"type",a.cylinder()?"Cylinder":"Plane"},
                    {"beforeMm",before},{"afterMm",after},{"deltaMm",delta},{"offsetMm",movement}};
    if(a.cylinder())row["cylinderSide"]=a.inner?"inner":"outer";
    return row;
}

void exclusions(QJsonObject& out,const QString& side,int count,
                const std::vector<Face>& faces,const std::vector<Choice>& choices,
                const std::vector<bool>& matched){
    QJsonArray missing;
    for(int id=1;id<=count;++id)if(!matched[id])missing.append(id);
    int ambiguous=0;
    for(int i=0;i<int(faces.size());++i)
        if(!matched[faces[i].id]&&choices[i].index>=0)++ambiguous;
    out["unmatched"+side]=int(missing.size());
    out["unmatched"+side+"Ids"]=missing;
    out["ambiguous"+side]=ambiguous;
    out["unsupported"+side]=count-int(faces.size());
}
} // namespace

void updateFaceTolerance(QJsonObject& changes,double toleranceMm){
    validateTolerance(toleranceMm);
    QJsonArray rows;
    int outside=0;
    for(const auto& item:changes["rows"].toArray()){
        auto row=item.toObject();
        const bool flag=magnitude(row)>toleranceMm+resolutionMm;
        row["outside"]=flag;
        outside+=flag;
        rows.append(row);
    }
    changes["rows"]=rows;
    changes["outsideCount"]=outside;
}

QJsonObject faceChanges(const Geometry& before,const Geometry& after,double toleranceMm){
    validateTolerance(toleranceMm);
    std::vector<Face> a,b;
    try{a=surfaces(before);b=surfaces(after);}
    catch(const Standard_Failure&){throw std::runtime_error("Could not read the CAD revision faces.");}
    std::vector<Choice> forward(a.size()),reverse(b.size());
    for(int i=0;i<int(a.size());++i)for(int j=0;j<int(b.size());++j){
        const auto cost=score(a[i],b[j]);
        if(cost<0)continue;
        forward[i].consider(j,cost);
        reverse[j].consider(i,cost);
    }
    // Never force an assignment. A tie, near-tie or competing face in either
    // direction leaves that face unmatched, independent of enumeration order.
    std::vector<bool> usedA(before.faces+1),usedB(after.faces+1);
    std::vector<QJsonObject> matches;
    for(int i=0;i<int(a.size());++i){
        const int j=forward[i].index;
        if(!forward[i].clear()||!reverse[j].clear()||reverse[j].index!=i)continue;
        usedA[a[i].id]=usedB[b[j].id]=true;
        matches.push_back(dimensions(a[i],b[j]));
    }
    std::stable_sort(matches.begin(),matches.end(),[](const auto& x,const auto& y){
        return magnitude(x)>magnitude(y);
    });
    QJsonArray rows;
    for(const auto& row:matches)rows.append(row);
    QJsonObject out{{"rows",rows},{"matchedCount",int(rows.size())},{"resolutionMm",resolutionMm}};
    exclusions(out,"Before",before.faces,a,forward,usedA);
    exclusions(out,"After",after.faces,b,reverse,usedB);
    updateFaceTolerance(out,toleranceMm);
    return out;
}
} // namespace zx
