#include "Delta.h"
#include "FaceChanges.h"
#include "occt/Kernel.h"
#include <BOPAlgo_CellsBuilder.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ListOfShape.hxx>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
TopoDS_Shape oneSolid(const Body& body){
    if(!body||!body->valid||!body->solid||body->solid->shape.IsNull()||
       body->solids!=1||body->faces<1||!std::isfinite(body->volume)||body->volume<=0)
        throw std::runtime_error("Choose one closed solid on each side of the comparison.");
    if(body->faces>faceChangeLimit)
        throw std::runtime_error("Revision comparison supports at most 2048 faces per solid.");
    // STEP often wraps a single solid in several compounds. Select the
    // actual solid so cells can be classified by membership in each input.
    TopExp_Explorer it(body->solid->shape,TopAbs_SOLID);
    if(!it.More())throw std::runtime_error("No solid to compare.");
    auto solid=it.Current();
    it.Next();
    if(it.More())throw std::runtime_error("Compare individual solids, not compounds.");
    return solid;
}

Delta partition(const Body& before,const Body& after){
    const auto a=oneSolid(before),b=oneSolid(after);
    if(a.IsEqual(b))return {{},{},before,{}};
    // Split only once, so all three regions use the same intersection curves.
    // Always use kernel precision, independently of the face review tolerance.
    TopTools_ListOfShape first,second,both;
    first.Append(a);second.Append(b);both.Append(a);both.Append(b);
    BOPAlgo_CellsBuilder cells;
    cells.SetArguments(both);
    cells.SetNonDestructive(true);
    cells.Perform();
    if(cells.HasErrors()||cells.HasWarnings())
        throw std::runtime_error("Could not reliably split the two solids for comparison.");
    auto region=[&](const TopTools_ListOfShape& include,const TopTools_ListOfShape& exclude)->Body{
        cells.RemoveAllFromResult();
        cells.AddToResult(include,exclude);
        if(cells.HasErrors()||cells.HasWarnings()||cells.Shape().IsNull())
            throw std::runtime_error("Could not isolate a material region.");
        if(!TopExp_Explorer(cells.Shape(),TopAbs_SOLID).More())return {};
        // Non-destructive Boolean results may still share unchanged faces.
        // Remeshing must not replace any triangulations on the source CAD.
        const auto copy=BRepBuilderAPI_Copy(cells.Shape()).Shape();
        return std::make_shared<Geometry>(measureShape(copy));
    };
    return {region(second,first),region(first,second),region(both,{}),{}};
}

double volume(const Body& b){return b?b->volume:0.;}
int count(const Body& b){return b?b->solids:0;}
QString relation(const Delta& d){
    if(!d.common)return "separate";
    if(d.added&&d.removed)return "mixed";
    if(d.added)return "added";
    if(d.removed)return "removed";
    return "equal";
}

QByteArray csv(const QJsonObject& report){
    const auto changes=report["changes"].toObject();
    const auto rows=changes["rows"].toArray();
    QByteArray header,bytes;
    // Keep summary columns available even when matching found no faces.
    for(qsizetype i=0;i<std::max<qsizetype>(1,rows.size());++i){
        QByteArray line;
        auto put=[&](const char* key,const QJsonValue& value){
            if(i==0){if(!header.isEmpty())header+=',';header+=key;}
            if(value.isDouble())line+=QByteArray::number(value.toDouble(),'g',17);
            else if(value.isBool())line+=value.toBool()?"true":"false";
            else if(value.isString()){
                // Only internal enum names; never write user-controlled
                // project names, paths, or spreadsheet formulas into cells.
                const auto label=value.toString().toLatin1();
                if(!std::all_of(label.begin(),label.end(),[](char c){
                    return (c>='a'&&c<='z')||(c>='A'&&c<='Z');
                }))throw std::runtime_error("Invalid comparison label.");
                line+=label;
            }
            line+=',';
        };
        for(auto key:{"beforeId","afterId","frame","relation","beforeMm3","afterMm3","addedMm3",
                      "removedMm3","commonMm3","netMm3","changedMm3","addedSolids",
                      "removedSolids","commonSolids","toleranceMm"})put(key,report[key]);
        for(auto key:{"matchedCount","outsideCount","unmatchedBefore","unmatchedAfter",
                      "ambiguousBefore","ambiguousAfter","unsupportedBefore","unsupportedAfter"})
            put(key,changes[key]);
        const auto face=rows.isEmpty()?QJsonObject{}:rows.at(i).toObject();
        for(auto key:{"beforeFace","afterFace","type","cylinderSide",
                      "beforeMm","afterMm","deltaMm","offsetMm","outside"})
            put(key,face[key]);
        line.chop(1);
        bytes+=line+"\r\n";
    }
    return header+"\r\n"+bytes;
}
} // namespace

Delta compareBodies(Body before,Body after,double toleranceMm){
    if(!(toleranceMm>=0&&toleranceMm<=1.e8))
        throw std::runtime_error("Use a face tolerance from 0 to 100000000 mm.");
    try{
        auto d=partition(before,after);
        const auto added=volume(d.added),removed=volume(d.removed),common=volume(d.common);
        // Check both balances independently. A zero net volume can still
        // represent a relocated hole or a whole translated component.
        auto verify=[&](double total,double exclusive){
            const auto residual=total-(common+exclusive);
            if(!std::isfinite(residual)||std::abs(residual)>std::max(1.e-8,1.e-7*total))
                throw std::runtime_error("Material balance failed. Inspect the two CAD solids.");
        };
        verify(before->volume,removed);
        verify(after->volume,added);
        d.report={{"frame","world"},{"relation",relation(d)},{"beforeMm3",before->volume},{"afterMm3",after->volume},
                  {"addedMm3",added},{"removedMm3",removed},{"commonMm3",common},
                  {"netMm3",after->volume-before->volume},{"changedMm3",added+removed},
                  {"addedSolids",count(d.added)},{"removedSolids",count(d.removed)},
                  {"commonSolids",count(d.common)},{"toleranceMm",toleranceMm},
                  {"changes",faceChanges(*before,*after,toleranceMm)}};
        return d;
    }catch(const Standard_Failure&){
        throw std::runtime_error("The CAD kernel could not compare these two solids.");
    }
}

void setDeltaTolerance(QJsonObject& report,double toleranceMm){
    auto changes=report["changes"].toObject();
    updateFaceTolerance(changes,toleranceMm);
    report["changes"]=changes;
    report["toleranceMm"]=toleranceMm;
}

void exportDelta(const QJsonObject& report,const QString& path){
    const auto suffix=QFileInfo(path).suffix().toLower();
    if(suffix!="json"&&suffix!="csv")throw std::runtime_error("Choose a .json or .csv comparison report.");
    const auto bytes=suffix=="csv"?csv(report):QJsonDocument(report).toJson(QJsonDocument::Indented);
    QSaveFile file(path);
    if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||!file.commit())
        throw std::runtime_error("Could not save the comparison report.");
}
} // namespace zx
