#include "Reports.h"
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
QString componentChanges(const Assembly& current,const Build& before,const Assembly& proposed,const Build& after,size_t i) {
    if(i>=current.parts.size())return "Added";
    if(i>=proposed.parts.size())return "Removed";
    const auto& a=current.parts[i];
    const auto& b=proposed.parts[i];
    QStringList fields;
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
