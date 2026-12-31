#include "Fits.h"
#include "Server.h"
#include "adapters/Exchange.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QDateTime>
#include <QRegularExpression>
#include <QtEndian>
#include <iostream>
#include <stdexcept>
#ifdef Q_OS_WIN
#include <io.h>
#include <fcntl.h>
#endif

namespace zx::ai {
void addSequences(Registry&);
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
QString trusted(const QString& value,bool folder){
    QFileInfo f(value);
    require(f.isAbsolute()&&!f.canonicalFilePath().isEmpty(),"Configure an existing absolute path.");
    require(folder?f.isDir():(f.isFile()&&f.isExecutable()),"Check the configured directory or executable.");
    return f.canonicalFilePath();
}
void registerTools(Registry& r,const Config& config){
    r.add("zerix_capabilities","Report local CAD units, optional renderer and export availability, workspace access and tool contract.",
          object(),false,[](Context& c,const Json&){
        QString writes="New files only. No desktop or source changes.";
        if(c.readOnly)writes="Read-only. File creation and desktop changes disabled.";
        else if(!c.live.isEmpty())writes="New files only. Check zerix_live_state for current desktop permissions.";
        return Json{{"version",ZERIX_VERSION},{"contract","zerix.tools/1"},{"length","mm"},{"angle","deg"},
                    {"mass","g"},{"density","g/cm3"},{"componentIdsStartAt",1},{"readOnly",c.readOnly},
                    {"blender",!c.blender.isEmpty()},{"freecad",!c.freecad.isEmpty()},
                    {"maxParts",96},{"liveConfigured",!c.live.isEmpty()},{"writes",writes}};
    });
    r.add("zerix_files","List supported files in the selected workspace. Use these names without directories.",
          object({{"offset",integer("Zero-based page offset.")}}),false,[](Context& c,const Json& a){
        auto names=c.files();int begin=a["offset"].toInt();
        require(begin>=0&&begin<=names.size(),"Invalid file list offset.");
        QJsonArray rows;
        for(int i=begin;i<names.size()&&rows.size()<200;++i){
            QFileInfo f(QDir(c.workspace),names[i]);
            rows.append(Json{{"name",names[i]},{"bytes",double(f.size())},
                             {"modifiedUtc",f.lastModified().toUTC().toString(Qt::ISODateWithMs)}});
        }
        Json result{{"files",rows},{"total",int(names.size())}};
        if(begin+rows.size()<names.size())result["nextOffset"]=int(begin+rows.size());
        return result;
    });
    r.add("zerix_image","View a workspace PNG, including rendered designs. Returns MCP image content or base64 in local JSON. Maximum 4 MiB.",
          object({{"input",str("Workspace PNG filename.")}},{"input"}),false,[](Context& c,const Json& a){
        QFile f(c.input(a["input"].toString()));
        require(QFileInfo(f).suffix().toLower()=="png"&&f.size()<=4*1024*1024&&f.open(QFile::ReadOnly),
                "Use a PNG up to 4 MiB. Render a smaller preview if needed.");
        auto bytes=f.readAll();
        require(bytes.size()>=45&&bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a0000000d49484452"))&&
                bytes.endsWith(QByteArray::fromHex("0000000049454e44ae426082")),"Invalid PNG file.");
        auto w=qFromBigEndian<quint32>(bytes.constData()+16),h=qFromBigEndian<quint32>(bytes.constData()+20);
        require(w&&w<=4096&&h&&h<=4096,"Use PNG dimensions up to 4096 pixels per side.");
        return Json{{"mimeType","image/png"},{"width",int(w)},{"height",int(h)},{"data",QString::fromLatin1(bytes.toBase64())}};
    });
    addDesign(r);addOperations(r);addSections(r);addFits(r);addInspection(r);addRender(r);addPattern(r);addParameters(r);addCuts(r);addSequences(r);
    if(!config.live.isEmpty())addLive(r);
}

Json readObject(){
    QFile f;
    require(f.open(stdin,QFile::ReadOnly),"Cannot read standard input.");
    QByteArray data=f.read(requestLimit+1);
    require(data.size()<=requestLimit,"Tool input exceeds 2 MiB.");
    auto doc=QJsonDocument::fromJson(data);
    require(doc.isObject(),"Pass a UTF-8 JSON object on standard input.");
    return doc.object();
}
const Tool& lookup(const Registry& r,const Config& config,const QString& name,const Json& args){
    auto tool=r.find(name);
    require(tool,"Unknown tool. Request the current tools list.");
    require(!config.readOnly||tool->readOnly(),"This session is read-only.");
    validate(tool->schema,args);
    return *tool;
}

Json runJob(const Registry& r,const Config& config,const QString& name,Json args,const QString& dir){
    const auto& tool=lookup(r,config,name,args);
    Context c;
    c.workspace=config.workspace;c.readOnly=config.readOnly;c.staging=dir;
    c.blender=config.blender;c.freecad=config.freecad;c.live=config.live;
    QString inputHash;
    if(args.contains("input")){
        inputHash=sha256(c.input(args["input"].toString()));
        auto expected=args.take("expectedSha256").toString().toLower();
        require(expected.isEmpty()||inputHash==expected,"Stale input. Inspect the new revision first.");
    }
    auto result=tool.fn(c,args);
    require(!result.contains("ok")||result["ok"].toBool(),"CAD operation failed.");
    if(!inputHash.isEmpty())result["inputSha256"]=inputHash;
    result["ok"]=true;
    return result;
}
}

Json invoke(const Registry& r,const Config& config,const QString& name,const Json& args,const std::atomic_bool* cancel){
    try{
        const auto& tool=lookup(r,config,name,args);
        if(cancel&&*cancel)return failure("Cancelled.");
        // The parent publishes files. The desktop commits live changes itself
        // and may finish even if the worker is interrupted after dispatch.
        const bool publishes=tool.effect==Effect::Publish;
        QTemporaryDir job((publishes?config.workspace:QDir::tempPath())+"/.zerix-job-XXXXXX");
        require(job.isValid(),"Cannot create an isolated working directory.");
        Context publish;
        publish.workspace=config.workspace;publish.staging=job.path();publish.readOnly=config.readOnly;
        if(publishes)publish.output(args["output"].toString());
        QStringList flags{"--workspace",config.workspace};
        if(config.readOnly)flags<<"--read-only";
        if(!config.blender.isEmpty())flags<<"--blender"<<config.blender;
        if(!config.freecad.isEmpty())flags<<"--freecad"<<config.freecad;
        if(!config.live.isEmpty()&&(name.startsWith("zerix_live_")||name=="zerix_capabilities"))
            flags<<"--live"<<config.live;
        flags<<"--worker"<<job.path()<<name;
        QProcess child;
        child.setWorkingDirectory(QCoreApplication::applicationDirPath());
        child.setStandardErrorFile(QProcess::nullDevice());
        child.start(QCoreApplication::applicationFilePath(),flags);
        require(child.waitForStarted(10000),"Cannot start the CAD worker.");
        if(cancel&&*cancel){child.kill();child.waitForFinished(3000);return failure("Cancelled.");}
        child.write(compact(args));child.closeWriteChannel();
        QElapsedTimer timer;timer.start();
        const int timeout=name=="zerix_render"?330000:180000;
        auto interrupted=[&](const QString& why){
            return failure(tool.desktopChange()
                ?why+" A desktop change may have completed. Check zerix_live_state before retrying."
                :why);
        };
        while(!child.waitForFinished(100)&&child.state()!=QProcess::NotRunning){
            if((cancel&&*cancel)||timer.elapsed()>timeout||child.bytesAvailable()>responseLimit){
                child.kill();child.waitForFinished(3000);
                return interrupted(cancel&&*cancel?"Cancelled.":"Worker time or output limit exceeded.");
            }
        }
        if(cancel&&*cancel)return interrupted("Cancelled.");
        auto response=child.readAllStandardOutput();
        if(response.size()>responseLimit)return interrupted("The result is too large. Request a smaller selection.");
        auto packet=QJsonDocument::fromJson(response);
        if(child.exitStatus()!=QProcess::NormalExit||!packet.isObject())
            return interrupted("The CAD worker stopped unexpectedly. The result is unknown.");
        auto result=packet.object();
        if(child.exitCode()!=0||!result["ok"].toBool())
            return failure(result["error"].toString("The CAD operation failed.").left(2048));
        if(publishes)publish.publish(result);
        return result;
    }catch(const std::exception& e){return failure(QString::fromUtf8(e.what()));}
}
namespace {
Json batch(const Registry& r,const Config& config,const Json& request){
    require(request.size()==1&&request["steps"].isArray(),"Supply a steps array.");
    auto steps=request["steps"].toArray();
    require(steps.size()>0&&steps.size()<=32,"Run between 1 and 32 ordered tool calls.");
    // Check access and schemas for every step before starting the workflow.
    for(const auto& item:steps){
        auto step=item.toObject();
        require(step.size()==2&&step["arguments"].isObject(),"Each step needs name and arguments.");
        lookup(r,config,step["name"].toString(),step["arguments"].toObject());
    }
    QJsonArray results;
    for(const auto& item:steps){
        auto step=item.toObject();auto name=step["name"].toString();
        auto result=invoke(r,config,name,step["arguments"].toObject());
        results.append(Json{{"name",name},{"result",result}});
        if(!result["ok"].toBool())return Json{{"ok",false},{"failedStep",int(results.size())},
                                             {"error",result["error"]},{"steps",results}};
    }
    return {{"ok",true},{"steps",results}};
}
}
}

int main(int argc,char** argv){
    using namespace zx::ai;
#ifdef Q_OS_WIN
    _setmode(_fileno(stdin),_O_BINARY);
    _setmode(_fileno(stdout),_O_BINARY);
#endif
    QCoreApplication app(argc,argv);
    Json result;
    try{
        zx::configureResources();
        auto flags=app.arguments().mid(1);
        Config cfg;
        while(!flags.isEmpty()){
            auto opt=flags.first();
            if(opt=="--read-only"){cfg.readOnly=true;flags.removeFirst();continue;}
            if(opt=="--live"){
                require(cfg.live.isEmpty()&&flags.size()>=2&&flags[1].size()==32&&
                        QRegularExpression("^[0-9a-f]{32}$").match(flags[1]).hasMatch(),
                        "Set --live once with the 32 lowercase hexadecimal characters from Zerix.");
                flags.removeFirst();cfg.live=flags.takeFirst();continue;
            }
            if(opt!="--workspace"&&opt!="--blender"&&opt!="--freecad")break;
            require(flags.size()>=2,"Missing option value.");
            flags.removeFirst();auto path=trusted(flags.takeFirst(),opt=="--workspace");
            if(opt=="--workspace")cfg.workspace=path;
            else if(opt=="--blender")cfg.blender=path;
            else cfg.freecad=path;
        }
        const auto action=flags.empty()?QString("stdio"):flags.takeFirst();
        if(action=="--help"){
            std::cout<<"zerix-agent --workspace ABS_DIR [--read-only] [--live SESSION] [--blender ABS_EXE] [--freecad ABS_CMD] "
                       "[stdio | tools | call TOOL | batch]\nDefault: MCP stdio. Pass JSON on stdin for call or batch.\n";
            return 0;
        }
        Registry r;registerTools(r,cfg);
        if(action=="tools"&&flags.empty())
            result={{"ok",true},{"contract","zerix.tools/1"},{"version",ZERIX_VERSION},{"tools",r.list(cfg.readOnly)}};
        else {
            require(!cfg.workspace.isEmpty(),"Set --workspace to an existing absolute project directory.");
            if(action=="stdio"&&flags.empty())return serve(r,cfg);
            if(action=="call"&&flags.size()==1)result=invoke(r,cfg,flags[0],readObject());
            else if(action=="batch"&&flags.empty())result=batch(r,cfg,readObject());
            else if(action=="--worker"&&flags.size()==2)result=runJob(r,cfg,flags[1],readObject(),trusted(flags[0],true));
            else throw std::runtime_error("Run zerix-agent --help for usage.");
        }
    }catch(const std::exception& e){result=failure(QString::fromUtf8(e.what()));}
    catch(...){result=failure("Unrecognized CAD error. No result available.");}
    std::cout<<compact(result).constData()<<'\n';
    return result["ok"].toBool()?0:1;
}
