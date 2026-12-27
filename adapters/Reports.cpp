#include "Reports.h"
#include "Variants.h"
#include <QMap>
#include <QSaveFile>
#include <QJsonArray>
#include <stdexcept>

namespace zx {
namespace {
QString cell(QString s){
    auto trimmed=s.trimmed();
    if(!trimmed.isEmpty()&&QString("=+-@").contains(trimmed.front()))s.prepend(QChar(39));
    return QString("\"")+s.replace("\"","\"\"")+"\"";
}
QString number(QJsonValue v,int digits=6){
    return v.isDouble()?QString::number(v.toDouble(),'f',digits):QString{};
}
}
void writeScanCsv(const Assembly& data,const QJsonObject& report,const QString& path){
    QByteArray csv="\xef\xbb\xbf" "ID A,Component A,ID B,Component B,State,Gap mm,Overlap mm3,Threshold mm,Complete,Error\r\n";
    for(auto entry:report["findings"].toArray()){
        auto r=entry.toObject();
        int a=r["a"].toInt(),b=r["b"].toInt();
        QStringList values{QString::number(a),cell(data.parts.at(a-1).name),QString::number(b),
            cell(data.parts.at(b-1).name),r["state"].toString(),number(r["gapMm"],9),number(r["overlapMm3"],9),
            number(report["clearanceMm"]),report["complete"].toBool()?"yes":"no",cell(r["error"].toString())};
        csv+=values.join(',').toUtf8()+"\r\n";
    }
    QSaveFile f(path);
    if(!f.open(QIODevice::WriteOnly)||f.write(csv)!=csv.size()||!f.commit())
        throw std::runtime_error("Could not save the comparison report.");
}
void writeVariantsCsv(const QString& path,const QJsonObject& report){
    QStringList names;
    for(auto row:report["baseParameters"].toArray())names.append(row.toObject()["name"].toString());
    QStringList header{"Name","Status"};
    for(const auto& name:names)header.append(cell(name+" (mm)"));
    header<< "Mass g"<<"Volume sum mm3"<<"Size X mm"<<"Size Y mm"<<"Size Z mm"
          <<"ID A"<<"ID B"<<"State"<<"Gap mm"<<"Overlap mm3"<<"Error";
    QByteArray csv="\xef\xbb\xbf"+header.join(',').toUtf8()+"\r\n";
    auto decimal=[](QJsonValue v){return v.isDouble()?QString::number(v.toDouble(),'g',16):QString{};};
    for(auto item:report["rows"].toArray()){
        const auto row=item.toObject();
        const bool ok=row["ok"].toBool();
        QStringList fields{cell(row["name"].toString()),ok?"OK":"Error"};
        QMap<QString,QString> values;
        for(auto entry:row[ok?"parameters":"values"].toArray()){
            auto p=entry.toObject();
            values[p["name"].toString()]=decimal(p["value"]);
        }
        for(const auto& name:names)fields.append(values.value(name));
        fields<<decimal(row["massG"])<<decimal(row["volumeSumMm3"]);
        auto size=row["sizeMm"].toArray();
        for(int i=0;i<3;i++)fields.append(i<size.size()?decimal(size.at(i)):QString{});
        const auto pair=row["pair"].toObject();
        fields<<decimal(pair["a"])<<decimal(pair["b"])<<pair["state"].toString()
              <<decimal(pair["gapMm"])<<decimal(pair["overlapMm3"])<<cell(row["error"].toString());
        csv+=fields.join(',').toUtf8()+"\r\n";
    }
    QSaveFile out(path);
    if(!out.open(QIODevice::WriteOnly)||out.write(csv)!=csv.size()||!out.commit())
        throw std::runtime_error("Unable to save the variants report.");
}
void writeStudyCsv(const QString& file,const QJsonObject& report) {
    auto id=[&](const char* key){return QByteArray::number(report[key].toInt());};
    QByteArray csv="\xef\xbb\xbf" "Joint ID,Moving ID,Reference ID,Sample,Position ";
    csv+=report["unit"].toString().toUtf8()+",State,Gap mm,Overlap mm3\r\n";
    const auto prefix=id("joint")+","+id("moving")+","+id("fixed")+",";
    int index=0;
    for(auto entry:report["rows"].toArray()){
        const auto row=entry.toObject();
        csv+=prefix+QByteArray::number(++index)+","+QByteArray::number(row["value"].toDouble(),'g',17)+","
            +row["state"].toString().toUtf8()+","+QByteArray::number(row["gapMm"].toDouble(),'g',17)+","+QByteArray::number(row["overlapMm3"].toDouble(),'g',17)+"\r\n";
    }
    QSaveFile out(file);
    if(!out.open(QIODevice::WriteOnly)||out.write(csv)!=csv.size()||!out.commit())
        throw std::runtime_error("Unable to save the study. Check the destination folder.");
}
// Compare formulas independently of the shape cache. Two expressions can
// produce the same solid now and behave differently on the next resize.
namespace {
void compareRows(QJsonArray& changes,int slot,const QString& field,const QJsonArray& before,const QJsonArray& after){
    QMap<QString,QJsonObject> edits;
    auto collect=[&](const QJsonArray& rows,QString side){
        for(int i=0;i<rows.size();++i){
            auto row=rows.at(i).toObject();
            auto key=row.take(field).toString();
            if(field=="key")row["position"]=i+1;
            edits[key][side]=row;
        }
    };
    collect(before,"before");collect(after,"after");
    for(auto it=edits.begin();it!=edits.end();++it){
        auto& edit=it.value();
        if(edit.value("before")==edit.value("after"))continue;
        edit[field]=it.key();
        if(slot)edit["slot"]=slot;
        changes.append(edit);
    }
}
}
QJsonArray cutChanges(const Assembly& current,const Assembly& proposed){
    QJsonArray changes;
    for(size_t i=0;i<std::max(current.parts.size(),proposed.parts.size());++i)
        compareRows(changes,int(i+1),"key",i<current.parts.size()?cutRows(current.parts[i].shape):QJsonArray{},
                    i<proposed.parts.size()?cutRows(proposed.parts[i].shape):QJsonArray{});
    return changes;
}
QJsonArray equationChanges(const Assembly& current,const Assembly& proposed){
    QJsonArray changes;
    compareRows(changes,0,"name",parameterRows(current),parameterRows(proposed));
    for(size_t i=0;i<std::max(current.parts.size(),proposed.parts.size());++i)
        compareRows(changes,int(i+1),"field",i<current.parts.size()?bindingRows(current.parts[i]):QJsonArray{},
            i<proposed.parts.size()?bindingRows(proposed.parts[i]):QJsonArray{});
    return changes;
}
QString componentChanges(const Assembly& current,const Build& before,const Assembly& proposed,const Build& after,size_t i) {
    if(i>=current.parts.size())return "Added";
    if(i>=proposed.parts.size())return "Removed";
    const auto& a=current.parts[i];
    const auto& b=proposed.parts[i];
    QStringList fields;
    if(a.shape.bends!=b.shape.bends)fields.append("Bend sequence");
    if(a.shape.kind==Kind::Sheet&&b.shape.kind==Kind::Sheet&&a.shape.kFactor!=b.shape.kFactor)
        fields.append(QString("K-factor  %1 → %2").arg(a.shape.kFactor).arg(b.shape.kFactor));
    if(a.shape.cuts!=b.shape.cuts)fields.append("Feature history");
    if(a.bindings!=b.bindings)fields.append("Dimension links");
    if(a.name!=b.name)fields.append("Name");
    if(before.keys[i]!=after.keys[i])fields.append("Geometry");
    if(a.rgb!=b.rgb)fields.append("Color");
    if(a.density!=b.density)fields.append("Density");
    if(a.parent!=b.parent||a.mate!=b.mate||a.hole!=b.hole||
       (a.mate>=3&&(a.target!=b.target||a.source!=b.source||a.sourceHole!=b.sourceHole))||
       (a.mate>=4&&(a.axis!=b.axis||a.lower!=b.lower||a.upper!=b.upper)))fields.append("Attachment");
    if(a.mate>=4&&a.mate==b.mate&&a.travel!=b.travel)
        fields.append(QString("Travel  %1 → %2 %3").arg(a.travel).arg(b.travel).arg(a.mate==4?"°":"mm"));
    auto differs=[](Vec u,Vec v){return u.x!=v.x||u.y!=v.y||u.z!=v.z;};
    if(differs(a.offset,b.offset)||differs(a.angles,b.angles))fields.append("Placement");
    else if(fields.isEmpty() && (differs(before.poses[i].origin,after.poses[i].origin)||
            before.poses[i].rotation!=after.poses[i].rotation))fields.append("Moved with parent");
    return fields.join("   ·   ");
}
}
