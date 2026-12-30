#include "Agent.h"
#include "adapters/Assembly.h"
#include "adapters/Exchange.h"
#include "adapters/PartJson.h"
#include "adapters/sqlite/Project.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>
#include <cmath>
#include <stdexcept>

namespace zx::ai {
Json designStats(Json stats); // Design.cpp translates native indices and mate codes.

namespace {
const QStringList models{"zasm","zirex","step","stp"};
const QStringList assemblyOutputs{"zasm","step","stp","stl","glb","3mf","csv","svg"};
const QStringList solidOutputs{"step","stp","stl","glb","3mf"};
const QStringList projectOutputs{"zirex","step","stp","stl","glb","3mf","scad","svg","dxf"};

QString extension(const QString& name){return QFileInfo(name).suffix().toLower();}

QString path(Context& ctx,const Json& args,bool write,const QStringList& allowed){
    const QString key=write?"output":"input";
    const auto name=args.value(key).toString();
    if(!allowed.contains(extension(name)))
        throw std::runtime_error(("Choose "+key+" with extension ."+allowed.join(", .")+".").toStdString());
    return write?ctx.output(name):ctx.input(name);
}
QString assembly(Context& ctx,const Json& a){return path(ctx,a,false,{"zasm"});}
QString project(Context& ctx,const Json& a){return path(ctx,a,false,{"zirex"});}

Json bounded(Json schema,double minimum,double maximum){
    schema["minimum"]=minimum;
    schema["maximum"]=maximum;
    return schema;
}

Json solidInfo(const Geometry& g,const Document* doc=nullptr){
    Json result{{"geometryValid",g.valid},{"solids",g.solids},{"faces",g.faces},
                {"sizeMm",QJsonArray{g.high.x-g.low.x,g.high.y-g.low.y,g.high.z-g.low.z}},
                {"volumeMm3",g.volume},{"areaMm2",g.area},{"editable",doc!=nullptr}};
    if(doc){
        result["part"]=partJson(doc->part());
        result["revision"]=qint64(doc->revision());
        result["canUndo"]=doc->canUndo();
        result["canRedo"]=doc->canRedo();
    }
    return result;
}

Json partFields(){
    return {{"profile",str("Default plate. For a cylinder omit width and set fillet to 0.",{"plate","cylinder"})},
            {"length",bounded(num("Plate length or cylinder outer diameter in mm. Default 80."),.1,10000)},
            {"width",bounded(num("Plate width in mm. Default 50."),.1,10000)},
            {"thickness",bounded(num("Extrusion height in mm. Default 10."),.1,10000)},
            {"fillet",bounded(num("Corner radius in mm. Zero for square corners."),0,5000)},
            {"holes",bounded(integer("Number of through holes. Default 0, at most 1 for a cylinder."),0,64)},
            {"diameter",bounded(num("Through hole diameter in mm. Default 8."),.1,10000)},
            {"pitch",bounded(num("Hole spacing along X in mm. Default 20."),.1,10000)}};
}

Part parameters(const Json& args,Part p={}){
    if(args.contains("profile"))
        p.profile=args["profile"]=="plate"?Part::Profile::Plate:Part::Profile::Cylinder;
    if(p.profile==Part::Profile::Cylinder && args.contains("width"))
        throw std::runtime_error("Omit width for a cylinder. Its length is the outer diameter.");
    p.length=args["length"].toDouble(p.length);
    p.width=args["width"].toDouble(p.width);
    p.thickness=args["thickness"].toDouble(p.thickness);
    p.fillet=args["fillet"].toDouble(p.fillet);
    p.holes=args["holes"].toInt(p.holes);
    p.diameter=args["diameter"].toDouble(p.diameter);
    p.pitch=args["pitch"].toDouble(p.pitch);
    return p;
}

Json changeProject(Context& ctx,const Json& args){
    auto doc=loadProject(nativePath(project(ctx,args)));
    if(args["baseRevision"].toInteger(-1)!=qint64(doc.revision()))
        throw std::runtime_error("Revision conflict. Inspect the input again.");
    if(args.contains("action")){
        if(args["action"]=="undo")doc.undo();
        else doc.redo();
    }else{
        const auto next=parameters(args,doc.part());
        if(next==doc.part())throw std::runtime_error("Change at least one part parameter.");
        doc.commit(doc.preview(next));
    }
    auto result=solidInfo(build(doc.part()),&doc);
    saveProject(nativePath(path(ctx,args,true,{"zirex"})),doc);
    return result;
}

Json convert(Context& ctx,const Json& args){
    const auto input=path(ctx,args,false,models);
    const auto source=extension(input);
    const auto output=path(ctx,args,true,source=="zasm"?assemblyOutputs:
                           source=="zirex"?projectOutputs:solidOutputs);
    const bool dimensioned=args["dimensioned"].toBool();
    if(dimensioned && (source!="zirex" || extension(output)!="svg"))
        throw std::runtime_error("Dimensioned export requires .zirex input and .svg output.");
    if(source=="zasm"){
        auto design=loadAssembly(input);
        auto state=rebuild(design);
        outputAssembly(design,state,output);
        return {{"parts",int(design.parts.size())}};
    }
    if(source=="zirex"){
        auto doc=loadProject(nativePath(input));
        auto g=build(doc.part());
        if(extension(output)=="zirex")saveProject(nativePath(output),doc);
        else exportFile(output,g,&doc.part(),0x5C84A6,dimensioned);
        return {{"source",solidInfo(g,&doc)}};
    }
    auto g=readStep(nativePath(input));
    exportFile(output,g);
    return {{"source",solidInfo(g)}};
}

// The macro path, commands, working directory and FreeCAD user settings
// never come from the tool request. Only the inspected part data crosses.
Json freecadDocument(Context& ctx,const Json& args){
    if(ctx.freecad.isEmpty())
        throw std::runtime_error("Configure FreeCADCmd 1.0 or later with --freecad before exporting.");
    const auto macro=QCoreApplication::applicationDirPath()+"/services/freecad/part.FCMacro";
    if(!QFileInfo(macro).isFile())throw std::runtime_error("Missing installed FreeCAD worker.");
    const auto output=path(ctx,args,true,{"fcstd"});
    auto doc=loadProject(nativePath(project(ctx,args)));
    auto info=solidInfo(build(doc.part()),&doc);
    info["ok"]=true;

    QTemporaryDir tmp;
    if(!tmp.isValid())throw std::runtime_error("Cannot prepare the FreeCAD workspace.");
    const auto dest=tmp.filePath("part.FCStd");
    QFile spec(tmp.filePath("input.json"));
    const auto bytes=QJsonDocument(info).toJson(QJsonDocument::Compact);
    if(!spec.open(QIODevice::WriteOnly) || spec.write(bytes)!=bytes.size() || !spec.flush())
        throw std::runtime_error("Cannot prepare the FreeCAD input.");
    spec.close();

    auto env=QProcessEnvironment::systemEnvironment();
    env.insert("ZIREX_INPUT",spec.fileName());
    env.insert("ZIREX_OUTPUT",dest);
    QProcess worker;
    worker.setProcessEnvironment(env);
    worker.setWorkingDirectory(tmp.path());
    worker.setStandardInputFile(QProcess::nullDevice());
    worker.setStandardOutputFile(QProcess::nullDevice());
    worker.setStandardErrorFile(QProcess::nullDevice());
    worker.start(ctx.freecad,{"-u",tmp.filePath("user.cfg"),"-s",tmp.filePath("system.cfg"),macro});
    if(!worker.waitForStarted(8000))throw std::runtime_error("Cannot start the configured FreeCADCmd.");
    if(!worker.waitForFinished(120000)){
        worker.kill();
        worker.waitForFinished(5000);
        throw std::runtime_error("FreeCAD export timed out.");
    }
    QFile status(dest+".status.json");
    if(worker.exitStatus()!=QProcess::NormalExit || worker.exitCode()!=0 || !status.open(QIODevice::ReadOnly))
        throw std::runtime_error("FreeCAD export failed. Check FreeCADCmd 1.0 or later.");
    const auto reply=QJsonDocument::fromJson(status.read(4096)).object();
    const double volume=info.value("volumeMm3").toDouble();
    const double actual=reply.value("volumeMm3").toDouble(-1);
    if(!reply.value("ok").toBool() || actual<=0 || std::abs(volume-actual)>1.e-9+1.e-8*volume)
        throw std::runtime_error("FreeCAD did not confirm the expected solid volume.");
    QFile data(dest);
    if(!data.open(QIODevice::ReadOnly) || data.size()<4 || data.size()>64LL*1024*1024 ||
       data.peek(4)!=QByteArray::fromHex("504b0304"))
        throw std::runtime_error("FreeCAD did not produce a valid document.");
    data.close();
    if(!QFile::copy(dest,output))throw std::runtime_error("Cannot stage the FreeCAD document.");
    return {{"volumeMm3",actual},{"editable",true},{"sourceRevision",info.value("revision")}};
}

// Reuse the CLI's strict proposal grammar. The only two possible commands
// are non-mutating and the executable is selected by the installation.
Json proposal(Context& ctx,const Json& args){
    const auto input=project(ctx,args);
    QStringList command;
    QByteArray request;
    if(args.contains("text")){
        const auto text=args["text"].toString();
        if(text.contains(QChar::Null) || text.toUtf8().size()>1024)
            throw std::runtime_error("Use up to 1024 bytes of text without NUL characters.");
        command={"preview",input,text};
    }else{
        command={"propose",input};
        Json params{{"path","Pad.1.length"},{"value",args["value"]},{"unit",args["unit"].toString("mm")}};
        Json body{{"schema","zenix.command/1"},{"op","parameter.set"},{"args",params},
                  {"baseRevision",args["baseRevision"]},{"id",args["id"]},
                  {"doc",QFileInfo(input).completeBaseName()}};
        request=QJsonDocument(body).toJson(QJsonDocument::Compact);
    }
    QString program=QCoreApplication::applicationDirPath()+"/zerix-cli";
#ifdef Q_OS_WIN
    program+=".exe";
#endif
    QProcess worker;
    worker.setWorkingDirectory(QCoreApplication::applicationDirPath());
    worker.start(program,command);
    if(!worker.waitForStarted(5000))throw std::runtime_error("Cannot start the installed zerix-cli.");
    if(!request.isEmpty())worker.write(request);
    worker.closeWriteChannel();
    if(!worker.waitForFinished(60000)){
        worker.kill();
        worker.waitForFinished(5000);
        throw std::runtime_error("The part preview timed out.");
    }
    auto result=QJsonDocument::fromJson(worker.readAllStandardOutput()).object();
    if(worker.exitStatus()!=QProcess::NormalExit || worker.exitCode()!=0 || !result["ok"].toBool())
        throw std::runtime_error(result.value("error").toString("The part preview failed.").toStdString());
    if(result.contains("doc"))result["doc"]=QFileInfo(args["input"].toString()).completeBaseName();
    return result;
}

QString id(const Json& a,const QString& field="id"){return QString::number(a[field].toInt());}
QString scalar(const Json& a,const QString& field,double fallback=0){
    return QString::number(a[field].toDouble(fallback),'g',17);
}
Json command(const QStringList& args){
    auto result=assemblyCli(args);
    result.remove("output"); // Publication supplies the workspace name, never a staging path.
    if(result.value("parts").isArray() && result.contains("volumeSumMm3"))return designStats(result);
    return result;
}
}

void addOperations(Registry& r){
    const auto input=str("Existing workspace file name.");
    const auto output=str("New workspace file name including extension. Never overwrites.");
    const auto asmIn=str("Existing .zasm assembly file.");
    const auto asmOut=str("New .zasm file.");
    const auto single=str("Existing .zirex part file.");
    const auto revision=integer("Current revision from zerix_inspect.");
    const auto component=bounded(integer("One-based component ID from zerix_inspect."),1,96);

    r.add("zerix_inspect","Rebuild a .zasm, .zirex or STEP model. Return sizes in mm and either assembly components or solid properties and part history state.",
          object({{"input",input}},{"input"}),false,[](Context& c,const Json& a){
        auto file=path(c,a,false,models);
        if(extension(file)=="zasm")return command({"inspect",file});
        if(extension(file)=="zirex"){
            auto doc=loadProject(nativePath(file));
            return solidInfo(build(doc.part()),&doc);
        }
        return solidInfo(readStep(nativePath(file)));
    });

    auto fields=partFields();
    fields["output"]=str("New .zirex part file with native history.");
    r.add("zerix_part","Create a parametric plate or cylinder in mm. Use zerix_design for other shapes and assemblies.",
          object(fields,{"output"}),true,[](Context& c,const Json& a){
        Document doc(parameters(a));
        auto result=solidInfo(build(doc.part()),&doc);
        saveProject(nativePath(path(c,a,true,{"zirex"})),doc);
        return result;
    });
    fields["input"]=single;
    fields["baseRevision"]=revision;
    r.add("zerix_part_edit","Change one or more part parameters in mm. Omitted values stay unchanged. Save a new .zirex revision with undo history.",
          object(fields,{"input","baseRevision","output"}),true,changeProject);
    r.add("zerix_history","Undo or redo one saved part edit into a new .zirex file.",
          object({{"input",single},{"output",fields.value("output")},{"baseRevision",revision},
                  {"action",str("History operation.",{"undo","redo"})}},
                 {"input","output","baseRevision","action"}),true,changeProject);
    r.add("zerix_preview","Preview one English or Persian thickness edit and its volume change without saving.",
          object({{"input",single},{"text",str("Example: Set thickness to 12 mm")}},{"input","text"}),false,proposal);
    r.add("zerix_propose","Preview a structured zenix.command/1 thickness proposal for the given part revision. No change is applied.",
          object({{"input",single},{"baseRevision",revision},{"id",str("Caller request ID, 1 to 128 characters.")},
                  {"value",num("Positive absolute thickness.")},{"unit",str("Default mm.",{"mm","cm","m","in"})}},
                 {"input","baseRevision","id","value"}),false,proposal);

    r.add("zerix_freecad","Rebuild a native single part as a parametric FreeCAD document. Requires a configured FreeCADCmd 1.0+.",
          object({{"input",single},{"output",str("New .FCStd file.")}},{"input","output"}),true,freecadDocument);
    r.add("zerix_convert","Export .zasm, .zirex or STEP as STEP, STL, GLB or 3MF. Assemblies also support CSV bill of materials, A3 SVG and .zasm copies. Parts also support DXF, SVG, SCAD and .zirex copies.",
          object({{"input",input},{"output",output},{"dimensioned",boolean("Create a dimensioned .zirex to SVG sheet.")}},
                 {"input","output"}),true,convert);
    r.add("zerix_sample","Build an editable sample assembly. Stage includes slider 6 and hinge 8, duct uses a hollow loft, parameters links a shaft and housing, machining uses a constrained plate with editable cuts, sheet creates a four-bend hat section, robot has four SCARA axes (5, 9, 13, 14), fixture adds an adjustable divider for collision review. Dash is a fast slider with a 6 ms collision (parts 2 and 3). Shuttle has two fast sliders (2 and 4) and stops (3 and 5). Use component 1 of mold to compare draft directions or component 1 of housing to inspect wall thickness.",
          object({{"name",str("Sample name.",{"drive","flange","bearing","bracket","stage","duct","parameters","machining","sheet","robot","fixture","dash","shuttle","mold","housing"})},{"output",asmOut}},
                 {"name","output"}),true,[](Context& c,const Json& a){
        return command({"sample",a["name"].toString(),path(c,a,true,{"zasm"})});
    });
    r.add("zerix_extract","Export one component in world coordinates as STEP, STL, GLB or 3MF.",
          object({{"input",asmIn},{"id",component},{"output",output}},{"input","id","output"}),true,[](Context& c,const Json& a){
        auto model=loadAssembly(assembly(c,a));
        const int i=a["id"].toInt()-1;
        if(i<0 || i>=int(model.parts.size()))throw std::runtime_error("Unknown component number.");
        auto state=rebuild(model);
        auto& g=*state.world[i];
        exportFile(path(c,a,true,solidOutputs),g,nullptr,model.parts[i].rgb);
        return solidInfo(g);
    });
    r.add("zerix_pair","Measure minimum gap in mm and overlapping volume in mm³ between two components at rest.",
          object({{"input",asmIn},{"a",component},{"b",component}},{"input","a","b"}),false,[](Context& c,const Json& a){
        return command({"pair",assembly(c,a),id(a,"a"),id(a,"b")});
    });
    r.add("zerix_scan","Scan all pairs at rest for overlap, contact and small gaps. Check complete before relying on findings.",
          object({{"input",asmIn},{"limitMm",bounded(num("Near-clearance threshold in mm, default 0.2."),0,1000)}},
                 {"input"}),false,[](Context& c,const Json& a){
        return command({"scan",assembly(c,a),scalar(a,"limitMm",.2)});
    });
    r.add("zerix_mass","Compute assembly mass in g, global center in mm, inertia tensor and principal moments in g·mm². Each component counts independently, including overlaps.",
          object({{"input",asmIn}},{"input"}),false,[](Context& c,const Json& a){
        return command({"mass",assembly(c,a)});
    });
    r.add("zerix_motion","Export one animated GLB 2.0 clip in metres, Y up. Move a hinge or slider plus all descendants from lower "
          "to upper travel, optionally returning to the start. Other joints stay fixed. No collision checks. "
          "Use zerix_study to sample clearances first.",
          object({{"input",asmIn},{"joint",component},
                  {"seconds",bounded(num("Total clip duration including any return trip."),.1,120)},
                  {"mode",str("once for one pass, loop for out and back.",{"once","loop"})},
                  {"output",str("New .glb scene with an animation track.")}},
                 {"input","joint","seconds","mode","output"}),Effect::Publish,[](Context& c,const Json& a){
        return command({"motion",assembly(c,a),id(a,"joint"),scalar(a,"seconds"),a["mode"].toString(),path(c,a,true,{"glb"})});
    });
    r.add("zerix_study","Sample joint travel between both limits. Moving is the joint or a descendant. Fixed lies outside that branch. Collisions between samples can be missed.",
          object({{"input",asmIn},{"joint",component},{"moving",component},{"fixed",component},
                  {"samples",bounded(integer("Number of positions, default 12."),2,61)}},
                 {"input","joint","moving","fixed"}),false,[](Context& c,const Json& a){
        return command({"study",assembly(c,a),id(a,"joint"),id(a,"moving"),id(a,"fixed"),
                        QString::number(a["samples"].toInt(12))});
    });
    r.add("zerix_joint","Move a joint within its limits, updating descendants in a new assembly.",
          object({{"input",asmIn},{"id",component},{"value",num("Absolute hinge angle in degrees or slider travel in mm.")},
                  {"output",asmOut}},{"input","id","value","output"}),true,[](Context& c,const Json& a){
        return command({"joint",assembly(c,a),id(a),scalar(a,"value"),path(c,a,true,{"zasm"})});
    });
    r.add("zerix_dimension","Drive a numeric Sketch or Lathe constraint and rebuild the assembly into a new file.",
          object({{"input",asmIn},{"id",component},{"rule",bounded(integer("One-based constraint position from zerix_inspect."),1,512)},
                  {"value",num("New driving dimension in mm.")},{"output",asmOut}},
                 {"input","id","rule","value","output"}),true,[](Context& c,const Json& a){
        return command({"dimension",assembly(c,a),id(a),id(a,"rule"),scalar(a,"value"),path(c,a,true,{"zasm"})});
    });
    r.add("zerix_calibrate","Fit one effective Sheet K-factor to a measured blank length in mm for these exact bends and "
          "tangent lengths. Returns a proposed kFactor and a recalculated schedule. Use zerix_edit to apply to a copy.",
          object({{"input",asmIn},{"id",component},{"blankLengthMm",bounded(num("Unbent test strip length in mm."),.1,100000)}},
                 {"input","id","blankLengthMm"}),Effect::Read,[](Context& c,const Json& a){
        return command({"calibrate",assembly(c,a),id(a),scalar(a,"blankLengthMm")});
    });
    r.add("zerix_unfold","Calculate the developed blank of one Sheet. Returns local bend centers from the first edge, "
          "signed turns, neutral-axis allowances and estimated blank mass. Calibrate the K-factor before production.",
          object({{"input",asmIn},{"id",component}},{"input","id"}),Effect::Read,[](Context& c,const Json& a){
        return command({"unfold",assembly(c,a),id(a)});
    });
    r.add("zerix_unfold_export","Publish a Sheet blank as full-scale DXF in mm (CUT outline, BEND_UP and BEND_DOWN markings), "
          "dimensioned SVG or CSV bend schedule. Bend lines are references. No kerf or springback compensation.",
          object({{"input",asmIn},{"id",component},{"output",str("New .dxf, .svg or .csv file.")}},
                 {"input","id","output"}),Effect::Publish,[](Context& c,const Json& a){
        auto result=command({"unfold",assembly(c,a),id(a),path(c,a,true,{"dxf","svg","csv"})});
        const auto ext=extension(a["output"].toString());
        result["mimeType"]=ext=="csv"?"text/csv":ext=="svg"?"image/svg+xml":"image/vnd.dxf";
        return result;
    });
    r.add("zerix_layout","Export a DXF drawing of the stock and active machining contours on separate layers, in local XY mm. "
          "Each tool outline retains its nominal dimensions, even at overlaps. For Plate or extruded Sketch. Not CNC toolpaths.",
          object({{"input",asmIn},{"id",component},{"output",str("New .dxf file.")}},{"input","id","output"}),true,[](Context& c,const Json& a){
        return command({"layout",assembly(c,a),id(a),path(c,a,true,{"dxf"})});
    });
    r.add("zerix_profile","Export only the base Sketch or Lathe boundary as DXF. Use zerix_layout for machining contours.",
          object({{"input",asmIn},{"id",component},{"offsetMm",num("Default 0. Positive expands and negative contracts.")},
                  {"output",str("New .dxf file.")}},{"input","id","output"}),true,[](Context& c,const Json& a){
        return command({"profile",assembly(c,a),id(a),scalar(a,"offsetMm"),path(c,a,true,{"dxf"})});
    });
    r.add("zerix_boolean","Cut B from A, fuse both or extract their common volume. Output must contain at least one solid. Export as STEP, STL, GLB or 3MF.",
          object({{"input",asmIn},{"a",component},{"b",component},{"operation",str("Solid operation.",{"cut","fuse","common"})},
                  {"output",output}},{"input","a","b","operation","output"}),true,[](Context& c,const Json& a){
        return command({"boolean",assembly(c,a),id(a,"a"),id(a,"b"),a["operation"].toString(),path(c,a,true,solidOutputs)});
    });
}
}
