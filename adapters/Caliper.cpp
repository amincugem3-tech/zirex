#include "Caliper.h"
#include "occt/Kernel.h"
#include <BRepAdaptor_Surface.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Lin.hxx>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace zx {
namespace {
template<class F> auto checked(F fn){
    try{return fn();}
    catch(const Standard_Failure&){throw std::runtime_error("The CAD kernel could not measure these faces.");}
}
TopoDS_Face faceAt(const Geometry& g,int id){
    if(!g.valid||!g.solid||g.solid->shape.IsNull()||id<1||id>g.faces)
        throw std::runtime_error("Choose an existing face on a valid CAD component.");
    // Keep the display traversal including repeated faces of placed instances.
    for(TopExp_Explorer it(g.solid->shape,TopAbs_FACE);it.More();it.Next())
        if(--id==0)return TopoDS::Face(it.Current());
    throw std::runtime_error("The selected face no longer exists.");
}
double finiteValue(double x){
    if(!std::isfinite(x))throw std::runtime_error("The CAD measurement is not finite.");
    return x;
}
template<class T> QJsonArray xyz(const T& p){
    return {finiteValue(p.X()),finiteValue(p.Y()),finiteValue(p.Z())};
}
QString typeName(GeomAbs_SurfaceType type){
    switch(type){
    case GeomAbs_Plane:return "Plane";
    case GeomAbs_Cylinder:return "Cylinder";
    case GeomAbs_Cone:return "Cone";
    case GeomAbs_Sphere:return "Sphere";
    case GeomAbs_Torus:return "Torus";
    case GeomAbs_BezierSurface:return "Bezier";
    case GeomAbs_BSplineSurface:return "BSpline";
    case GeomAbs_SurfaceOfRevolution:return "Revolution";
    case GeomAbs_SurfaceOfExtrusion:return "Extrusion";
    case GeomAbs_OffsetSurface:return "Offset";
    default:return "Other";
    }
}
QJsonObject describe(const TopoDS_Face& f,int id,const BRepAdaptor_Surface& s){
    GProp_GProps props;
    BRepGProp::SurfaceProperties(f,props);
    const auto area=finiteValue(props.Mass());
    if(area<=0)throw std::runtime_error("The selected face has no measurable area.");
    QJsonObject row{{"face",id},{"type",typeName(s.GetType())},{"areaMm2",area},
                    {"center",xyz(props.CentreOfMass())},{"diameterMm",QJsonValue::Null},
                    {"axis",QJsonValue::Null},{"axisPoint",QJsonValue::Null},{"normal",QJsonValue::Null}};
    if(s.GetType()==GeomAbs_Plane){
        // A revolved planar cap can use an indirect gp_Ax3. Its nominal Z
        // axis then points against U x V. Orient the actual parameter frame
        // before applying topological reversal (also for placed STEP faces).
        const auto frame=s.Plane().Position();
        auto n=frame.XDirection().Crossed(frame.YDirection());
        if(f.Orientation()==TopAbs_REVERSED)n.Reverse();
        row["normal"]=xyz(n);
    }else if(s.GetType()==GeomAbs_Cylinder||s.GetType()==GeomAbs_Cone){
        const auto axis=s.GetType()==GeomAbs_Cylinder?s.Cylinder().Axis():s.Cone().Axis();
        row["axis"]=xyz(axis.Direction());
        row["axisPoint"]=xyz(axis.Location());
        if(s.GetType()==GeomAbs_Cylinder)row["diameterMm"]=finiteValue(2*s.Cylinder().Radius());
    }else if(s.GetType()==GeomAbs_Sphere)
        row["diameterMm"]=finiteValue(2*s.Sphere().Radius());
    return row;
}
double acute(const gp_Dir& a,const gp_Dir& b){
    const auto angle=finiteValue(a.Angle(b));
    return std::min(angle,std::numbers::pi-angle)*180/std::numbers::pi;
}
QByteArray csv(const QJsonObject& report){
    QByteArray header,row;
    auto put=[&](QByteArray key,QJsonValue val){
        if(!header.isEmpty()){header+=',';row+=',';}
        header+=key;
        if(val.isDouble())row+=QByteArray::number(val.toDouble(),'g',17);
        else if(val.isBool())row+=val.toBool()?"true":"false";
        else if(val.isString()){
            // Type names are ASCII letters. Never put project names in cells.
            const auto label=val.toString().toLatin1();
            if(label.isEmpty()||!std::all_of(label.begin(),label.end(),[](char c){
                return (c>='a'&&c<='z')||(c>='A'&&c<='Z');
            }))throw std::runtime_error("Invalid face type.");
            row+=label;
        }
    };
    for(QByteArray side:{"A","B"}){
        const auto face=report["face"+side].toObject();
        put("id"+side,report["id"+side]);
        put("face"+side,face["face"]);
        put("type"+side,face["type"]);
        put("area"+side+"Mm2",face["areaMm2"]);
        put("diameter"+side+"Mm",face["diameterMm"]);
    }
    for(auto key:{"distanceMm","angleDeg","axisDistanceMm"})put(key,report[key]);
    for(QByteArray key:{"from","to","deltaMm"}){
        const auto point=report[key].toArray();
        for(int i=0;i<3;i++)put((key=="deltaMm"?QByteArray("delta"):key)+"XYZ"[i],point.at(i));
    }
    for(auto key:{"nominalMm","toleranceMm","deviationMm","withinTolerance"})put(key,report[key]);
    return header+"\r\n"+row+"\r\n";
}
} // namespace

QJsonObject describeFace(const Geometry& g,int id){
    return checked([&]{
        const auto f=faceAt(g,id);
        return describe(f,id,BRepAdaptor_Surface(f));
    });
}
QJsonObject measureFaces(const Geometry& a,int faceA,const Geometry& b,int faceB){
    return checked([&]{
        const auto fa=faceAt(a,faceA),fb=faceAt(b,faceB);
        const BRepAdaptor_Surface sa(fa),sb(fb);
        // Use the finite, trimmed faces. Infinite axes and plane normals are
        // only auxiliary measurements and never substitute for the face gap.
        BRepExtrema_DistShapeShape query(fa,fb);
        if(!query.IsDone()||query.NbSolution()<1)
            throw std::runtime_error("No minimum distance found for these faces.");
        auto p=query.PointOnShape1(1),q=query.PointOnShape2(1);
        for(int i=2;i<=query.NbSolution();++i){
            const auto& u=query.PointOnShape1(i);
            const auto& v=query.PointOnShape2(i);
            if(u.SquareDistance(v)<p.SquareDistance(q)){p=u;q=v;}
        }
        QJsonObject report{{"faceA",describe(fa,faceA,sa)},{"faceB",describe(fb,faceB,sb)},
            {"distanceMm",finiteValue(p.Distance(q))},{"from",xyz(p)},{"to",xyz(q)},
            {"deltaMm",xyz(gp_Vec(p,q))},{"angleDeg",QJsonValue::Null},{"axisDistanceMm",QJsonValue::Null}};
        if(sa.GetType()==GeomAbs_Plane&&sb.GetType()==GeomAbs_Plane)
            report["angleDeg"]=acute(sa.Plane().Axis().Direction(),sb.Plane().Axis().Direction());
        if(sa.GetType()==GeomAbs_Cylinder&&sb.GetType()==GeomAbs_Cylinder){
            const auto first=sa.Cylinder().Axis(),second=sb.Cylinder().Axis();
            report["angleDeg"]=acute(first.Direction(),second.Direction());
            report["axisDistanceMm"]=finiteValue(gp_Lin(first).Distance(gp_Lin(second)));
        }
        return report;
    });
}
QJsonObject caliperReport(const Assembly& a,const Build& b,int idA,int faceA,int idB,int faceB){
    auto part=[&](int id)->const Geometry&{
        if(id<=0||id>int(a.parts.size())||b.world.size()!=a.parts.size()||!b.world.at(id-1))
            throw std::runtime_error("Choose an existing component in the current assembly.");
        return *b.world.at(id-1);
    };
    if(idA==idB&&faceA==faceB)throw std::runtime_error("Choose two distinct faces.");
    auto report=measureFaces(part(idA),faceA,part(idB),faceB);
    report["idA"]=idA;report["idB"]=idB;
    report["nameA"]=a.parts[idA-1].name;report["nameB"]=a.parts[idB-1].name;
    return report;
}
void setCaliperTolerance(QJsonObject& report,double nominal,double tolerance){
    if(!(nominal>=0&&nominal<=1e8&&tolerance>=0&&tolerance<=1e8))
        throw std::runtime_error("Use nominal distance and tolerance from 0 to 100000000 mm.");
    const auto d=report["distanceMm"].toDouble(-1);
    if(!std::isfinite(d)||d<0)throw std::runtime_error("A valid face distance is required.");
    const double delta=d-nominal;
    const auto roundoff=64*std::numeric_limits<double>::epsilon()*std::max({1.,nominal,d,tolerance});
    report["nominalMm"]=nominal;report["toleranceMm"]=tolerance;
    report["deviationMm"]=delta;report["withinTolerance"]=std::abs(delta)<=tolerance+roundoff;
}
void exportCaliper(const QJsonObject& report,const QString& path){
    const auto suffix=QFileInfo(path).suffix().toLower();
    if(suffix!="csv"&&suffix!="json")throw std::runtime_error("Choose a .csv or .json caliper report.");
    const auto bytes=suffix=="csv"?csv(report):QJsonDocument(report).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit())
        throw std::runtime_error("Could not save the caliper report.");
}
} // namespace zx
