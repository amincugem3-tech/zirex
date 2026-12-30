#include "Revision.h"
#include "Exchange.h"
#include "SceneGlb.h"
#include "SectionStudy.h"
#include <QFileInfo>
#include <stdexcept>

namespace zx {
namespace {
struct Selected {
    int id;
    QString name;
    Body solid;
};
Selected select(const Assembly& a,const Build& b,int id,bool local){
    if(id<1||id>int(a.parts.size()))throw std::runtime_error("Choose an existing component ID for each revision.");
    return {id,a.parts.at(id-1).name,(local?b.local:b.world).at(id-1)};
}
Selected load(const QString& path,int id,bool local){
    const auto a=sectionSource(path);
    return select(a,rebuild(a),id,local);
}
Delta compare(const Selected& before,const Selected& after,double toleranceMm,bool local){
    auto result=compareBodies(before.solid,after.solid,toleranceMm);
    auto& report=result.report;
    report["beforeId"]=before.id;report["beforeName"]=before.name;
    report["afterId"]=after.id;report["afterName"]=after.name;
    report["frame"]=local?"local":"world";
    return result;
}
}
Delta compareFiles(const QString& input,int beforeId,const QString& candidate,int afterId,
                   double toleranceMm,bool local){
    const auto before=load(input,beforeId,local);
    return compare(before,load(candidate,afterId,local),toleranceMm,local);
}
Delta compareParts(const Assembly& a,const Build& b,int beforeId,int afterId,
                   double toleranceMm,bool local){
    return compare(select(a,b,beforeId,local),select(a,b,afterId,local),toleranceMm,local);
}
QString exportRevision(const Delta& d,const QString& path,const QString& region){
    const QFileInfo target(path);
    if(target.exists()||target.isSymLink())throw std::runtime_error("Output already exists. Choose a new path.");
    const auto ext=target.suffix().toLower();
    if(region.isEmpty()&&(ext=="json"||ext=="csv")){
        exportDelta(d.report,path);
        return ext=="json"?"application/json":"text/csv";
    }
    const bool step=ext=="step"||ext=="stp";
    if((!step&&ext!="glb")||(step&&region.isEmpty()))
        throw std::runtime_error("Use JSON/CSV for a report, GLB for a scene, or specify added, removed or common for STEP or GLB.");
    std::vector<SceneMesh> meshes;
    for(const SceneMesh& m:{SceneMesh{d.added.get(),"added",0x13b897},
                            SceneMesh{d.removed.get(),"removed",0xf46353},
                            SceneMesh{d.common.get(),"common",0x91a9be}})
        if(m.shape&&(region.isEmpty()||region==m.name))meshes.push_back(m);
    if(meshes.empty())throw std::runtime_error("This region is unknown or contains no material.");
    if(step)exportFile(path,*meshes.front().shape);
    else writeSceneGlb(meshes,nativePath(path));
    return step?"model/step":"model/gltf-binary";
}
}
