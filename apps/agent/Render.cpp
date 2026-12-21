#include "Agent.h"
#include "Scene.h"
#include "adapters/SceneGlb.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QtEndian>

namespace zx::ai {
namespace {
Json bounded(Json schema,double minimum,double maximum) {
    schema["minimum"]=minimum;
    schema["maximum"]=maximum;
    return schema;
}

Json options(bool studio) {
    Json fields{
        {"input",str("Source workspace filename (.zasm, .zirex, .step or .stp).")},
        {"output",str(studio?"New .png render or .blend scene.":"New .png view.")},
        {"camera",str("Orthographic direction, default iso.",{"iso","front","top","right","back","left","bottom"})},
        {"width",bounded(integer("Width in pixels, default 1200."),320,2048)},
        {"height",bounded(integer("Height in pixels, default 900."),240,2048)},
        {"color",str("Optional surface override for all visible parts, six RGB hex digits without #.")},
        {"isolate",bounded(integer("Show only this one-based component ID in a .zasm assembly."),1,96)},
        {"explodeMm",bounded(num("Assembly explosion along Z, in mm, matching the desktop slider."),0,1000)}
    };
    if(studio){
        fields["samples"]=bounded(integer("Cycles samples per pixel, default 24."),1,128);
        fields["transparent"]=boolean("Transparent RGBA background without ground, default false.");
    }else{
        fields["highlight"]=bounded(integer("Emphasize this visible one-based component ID in an assembly."),1,96);
        fields["wire"]=boolean("Draw wireframe edges.");
        fields["grid"]=boolean("Draw the workplane grid, default true.");
        fields["dimensions"]=boolean("Overlay model dimensions.");
        fields["perspective"]=boolean("Use perspective projection instead of orthographic.");
        fields["section"]=str("Cut the visible geometry perpendicular to this axis.",{"x","y","z"});
        fields["fraction"]=bounded(num("Section position as fraction of visible bounds, default 0.5."),0,1);
        fields["flip"]=boolean("Keep the higher-coordinate side of the section plane.");
    }
    return object(fields,{"input","output"});
}

void runWorker(const QString& program,const QStringList& args,const QString& folder,bool studio) {
    QProcess worker;
    auto env=QProcessEnvironment::systemEnvironment();
    if(studio){
        env.remove("PYTHONPATH");
        env.remove("PYTHONHOME");
        env.insert("PYTHONNOUSERSITE","1");
    }else{
        env.insert("QT_QPA_PLATFORM","offscreen");
        env.insert("QT_SCALE_FACTOR","1");
    }
    worker.setWorkingDirectory(folder);
    worker.setProcessEnvironment(env);
    worker.setStandardInputFile(QProcess::nullDevice());
    worker.setStandardOutputFile(QProcess::nullDevice());
    worker.setStandardErrorFile(QProcess::nullDevice());
    worker.start(program,args);
    if(!worker.waitForStarted(8000))throw std::runtime_error(studio?
        "Cannot start Blender. Check the trusted --blender executable.":"Install the Zerix desktop application beside zerix-agent.");
    if(!worker.waitForFinished(studio?300000:90000)){
        worker.kill();worker.waitForFinished(5000);
        throw std::runtime_error("Image generation timed out. Reduce complexity or resolution.");
    }
    if(worker.exitStatus()!=QProcess::NormalExit || worker.exitCode()!=0)
        throw std::runtime_error(studio?"Blender could not create the studio output. Check your installation and model.":
                                        "Cannot create the viewport. Check model geometry and component IDs.");
}

Json generate(Context& ctx,const Json& p,bool studio) {
    const auto source=ctx.input(p["input"].toString());
    const auto target=p["output"].toString();
    const auto kind=QFileInfo(target).suffix().toLower();
    const auto ext=QFileInfo(source).suffix().toLower();
    if(!QStringList{"zasm","zirex","step","stp"}.contains(ext))
        throw std::runtime_error("Choose a .zasm, .zirex, .step or .stp source.");
    if(kind!="png" && (!studio || kind!="blend"))
        throw std::runtime_error(studio?"Choose a .png or .blend output.":"Choose a .png output.");
    if(studio && ctx.blender.isEmpty())
        throw std::runtime_error("Set a trusted --blender executable when starting the agent or use zerix_viewport.");
    if(!p.contains("section") && (p.contains("fraction") || p.contains("flip")))
        throw std::runtime_error("Specify a section axis when using fraction or flip.");
    if(ext!="zasm" && (p.contains("isolate") || p.contains("highlight") || p.contains("explodeMm")))
        throw std::runtime_error("Selection and explosion require an assembly.");
    if(p.contains("color") && !QRegularExpression("^[A-Fa-f0-9]{6}$").match(p["color"].toString()).hasMatch())
        throw std::runtime_error("Use six RGB hexadecimal digits without #.");
    const auto path=ctx.output(target);
    const auto bin=QCoreApplication::applicationDirPath();
    const auto camera=p["camera"].toString("iso");
    const int width=p["width"].toInt(1200),height=p["height"].toInt(900);
    QTemporaryDir scratch;
    if(!scratch.isValid())throw std::runtime_error("No temporary storage for rendering.");
    Json reply{{"mimeType",kind=="png"?"image/png":"application/x-blender"},
               {"width",width},{"height",height},{"camera",camera}};
    if(studio){
        const auto script=bin+"/services/blender/assembly.py";
        if(!QFileInfo(script).isFile() || !QFileInfo(bin+"/services/blender/studio.py").isFile())
            throw std::runtime_error("Install the Blender workers beside zerix-agent.");
        auto parts=sceneParts(source,p);
        std::vector<SceneMesh> meshes;
        for(auto& part:parts)meshes.push_back({part.body.get(),part.name,part.rgb});
        const auto file=scratch.filePath("assembly.glb");
        writeSceneGlb(meshes,nativePath(file));
        const int samples=p["samples"].toInt(24);
        QStringList args{"--background","--factory-startup","--disable-autoexec","--python-exit-code","1",
                         "--python",script,"--","--input",file,"--output",path,"--samples",QString::number(samples),
                         "--camera",camera,"--width",QString::number(width),"--height",QString::number(height)};
        if(p["transparent"].toBool())args<<"--transparent";
        runWorker(ctx.blender,args,scratch.path(),true);
        reply["samples"]=samples;
        reply["parts"]=int(parts.size());
    }else{
        auto desktop=bin+"/Zerix";
#ifdef Q_OS_WIN
        desktop+=".exe";
#endif
        runWorker(desktop,{"--agent-view",source,path,QString::fromUtf8(QJsonDocument(p).toJson(QJsonDocument::Compact))},
                  scratch.path(),false);
    }
    QFile artifact(path);
    if(!artifact.open(QFile::ReadOnly) || artifact.size()<200)
        throw std::runtime_error("Renderer did not produce the requested output.");
    if(kind=="png"){
        const auto header=artifact.read(24);
        if(header.size()!=24 || !header.startsWith(QByteArray::fromHex("89504e470d0a1a0a")) ||
           qFromBigEndian<quint32>(header.constData()+16)!=quint32(width) ||
           qFromBigEndian<quint32>(header.constData()+20)!=quint32(height))
            throw std::runtime_error("Unexpected render format or resolution.");
    }
    return reply;
}
}
void addRender(Registry& r) {
    r.add("zerix_viewport","Save a fast native CAD preview with optional wireframe, section, dimensions and component isolation. Works offline without Blender.",options(false),true,
          [](Context& c,const Json& args){return generate(c,args,false);});
    r.add("zerix_render","Use the configured Blender to render a studio PNG or create a .blend file with camera, lights and individual component meshes.",options(true),true,
          [](Context& c,const Json& args){return generate(c,args,true);});
}
}
