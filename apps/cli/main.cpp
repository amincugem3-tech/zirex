#include "adapters/Assembly.h"
#include "adapters/Draft.h"
#include "adapters/Wall.h"
#include "adapters/Inspection.h"
#include "adapters/Revision.h"
#include "adapters/Fit.h"
#include "adapters/FitWindow.h"
#include "adapters/FitStudy.h"
#include "adapters/PartJson.h"
#include "adapters/Exchange.h"
#include "adapters/SectionStudy.h"
#include "adapters/sqlite/Project.h"
#include "ports/Geometry.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <cmath>
#include <iostream>
#include <optional>
#include <stdexcept>

namespace {
using namespace zx;
using Json = QJsonObject;

constexpr auto usage =
    "version | self-test | create OUTPUT [--profile plate|cylinder] [--length N --width N "
    "--thickness N --fillet N --holes N --diameter N --pitch N] | inspect INPUT | "
    "fits INPUT.zasm [OUT.json] | fit INPUT.zasm HOLE_ID HOLE_FACE SHAFT_ID SHAFT_FACE [--settings FILE.json] [OUT.csv|OUT.json] | "
    "fit-study INPUT.zasm REQUEST.json [OUT.csv|OUT.json] | fit-study-save INPUT.zasm REQUEST.json INDEX OUT.zasm | "
    "fit-window INPUT.zasm HOLE_ID HOLE_FACE SHAFT_ID SHAFT_FACE --settings FILE.json [OUT.csv|OUT.json] | "
    "delta INPUT BEFORE_ID CANDIDATE AFTER_ID TOLERANCE_MM [--local] [OUTPUT [added|removed|common]] | "
    "faces INPUT ID [FIRST COUNT] | caliper INPUT ID_A FACE_A ID_B FACE_B [NOMINAL_MM TOLERANCE_MM] [OUT.csv|OUT.json] | "
    "wall INPUT ID LOWER_MM UPPER_MM [--surface] [OUT.csv|OUT.json] | "
    "draft INPUT ID DX DY DZ MIN_DEG [OUT.csv|OUT.json] | "
    "convert INPUT OUTPUT | preview PROJECT TEXT | propose PROJECT < command.json | assembly sample drive|flange|bracket|bearing|stage|duct|parameters|machining|sheet|robot|fixture|dash|shuttle|mold|housing OUT | assembly audit FILE default|CLIP.zmotion moving|all|1,2:3,4 CLEARANCE_MM TOLERANCE_MS PAIR_BUDGET BUDGET [OUT.json] | assembly guard FILE default|CLIP.zmotion A B CLEARANCE_MM TOLERANCE_MS BUDGET [OUT.json] | assembly sweep FILE default|CLIP.zmotion SAMPLES CLEARANCE_MM [OUT.csv|OUT.json] | assembly sequence FILE default|CLIP.zmotion [OUT.zmotion | OUT.glb | TIME OUT.zasm | trace ID SAMPLES [OTHER] [OUT.csv]] | assembly motion FILE JOINT SECONDS once|loop OUT.glb | assembly calibrate FILE ID BLANK_MM | assembly unfold FILE ID [OUT.dxf|OUT.svg|OUT.csv] | assembly configure FILE NAME VALUE [NAME VALUE ...] OUT.zasm | assembly joint FILE ID VALUE OUT.zasm | assembly study FILE JOINT MOVING FIXED SAMPLES | assembly mass FILE | assembly pair FILE ID ID | assembly scan FILE [MM] | assembly section FILE X|Y|Z OFFSET_MM ID [OUT] | assembly sections FILE X|Y|Z COUNT ID [OUT] | assembly layout FILE ID OUT.dxf | assembly profile FILE ID OFFSET OUT.dxf | assembly dimension FILE ID RULE VALUE OUT.zasm";

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Part parsePart(const QStringList& args) {
    require(args.size() % 2 == 0, "Pair each option with its value.");
    Part p;
    QSet<QString> seen;
    for (qsizetype i = 0; i < args.size(); i += 2) {
        const auto& key = args[i];
        const auto& value = args[i+1];
        require(!seen.contains(key), "Duplicate option.");
        seen.insert(key);
        if (key == "--profile") {
            require(value == "plate" || value == "cylinder", "Choose plate or cylinder.");
            if (value == "cylinder") p.profile = Part::Profile::Cylinder;
            continue;
        }
        bool ok = false;
        if (key == "--holes") {
            p.holes = value.toInt(&ok);
            require(ok, "Hole count must be an integer.");
            continue;
        }
        const double n = value.toDouble(&ok);
        require(ok && std::isfinite(n), "Enter a finite dimension in millimetres.");
        if (key == "--length") p.length = n;
        else if (key == "--width") p.width = n;
        else if (key == "--thickness") p.thickness = n;
        else if (key == "--fillet") p.fillet = n;
        else if (key == "--diameter") p.diameter = n;
        else if (key == "--pitch") p.pitch = n;
        else throw std::runtime_error(usage);
    }
    require(p.profile == Part::Profile::Plate || !seen.contains("--width"),
            "For a cylinder, --length is its outer diameter. Omit --width.");
    return p;
}

QString suffix(const QString& path) {
    return QFileInfo(path).suffix().toLower();
}

struct Model {
    std::optional<Document> doc;
    Geometry geometry;
};

Model openModel(const QString& path) {
    const auto type = suffix(path);
    if (type == "zirex") {
        auto doc = loadProject(nativePath(path));
        auto g = build(doc.part());
        return {std::move(doc), std::move(g)};
    }
    require(type == "step" || type == "stp", "Open a Zerix project or STEP file.");
    return {std::nullopt, readStep(nativePath(path))};
}

void saveAs(const Model& model, const QString& path) {
    const QFileInfo target(path);
    require(!target.exists() && !target.isSymLink(), "Output already exists. Choose a new path.");
    const auto type = suffix(path);
    if (type == "zirex") {
        require(model.doc.has_value(), "STEP has no editable feature history.");
        saveProject(nativePath(path), *model.doc);
    } else {
        require(type == "step" || type == "stp" || type == "stl" ||
                type == "svg" || type == "dxf" || type == "glb" || type == "3mf" || type == "scad", "Unknown output format.");
        if (type == "dxf" || type == "svg" || type == "scad")
            require(model.doc.has_value(), "Profiles require a parametric Zerix document.");
        exportFile(path, model.geometry, model.doc ? &model.doc->part() : nullptr);
    }
}

QJsonArray dimensions(const Geometry& g) {
    return {g.high.x - g.low.x, g.high.y - g.low.y, g.high.z - g.low.z};
}

Json inspect(const Model& model) {
    const auto& g = model.geometry;
    Json result{{"geometryValid", g.valid}, {"sizeMm", dimensions(g)}, {"volumeMm3", g.volume},
                {"areaMm2", g.area}, {"faces", g.faces}, {"solids", g.solids},
                {"editable", model.doc.has_value()}};
    if (model.doc) {
        const auto& p = model.doc->part();
        result["revision"] = qint64(model.doc->revision());
        result["part"] = partJson(p);
    }
    return result;
}

Json preview(const Document& doc, const Proposal& proposal) {
    const auto before = build(doc.part());
    const auto after = build(proposal.part);
    const auto delta = after.volume - before.volume;
    return {{"baseRevision", qint64(doc.revision())}, {"status", "needs_review"},
            {"sourceChanged", false}, {"geometryValid", after.valid}, {"sizeMm", dimensions(after)},
            {"thicknessMm", proposal.part.thickness},
            {"volumeMm3", Json{{"before", before.volume}, {"after", after.volume}, {"delta", delta}}},
            {"percentChange", delta * 100.0 / before.volume}};
}

void exactFields(const Json& object, std::initializer_list<const char*> names) {
    require(object.size() == qsizetype(names.size()), "Wrong number of fields.");
    for (const char* name : names) require(object.contains(name), "Missing command field.");
}

// A single, read-only operation from the roadmap. The caller supplies the file
// path separately. Request data cannot select a file, run code or authorize save.
Json propose(const Document& doc, const QString& name, const QByteArray& data) {
    require(!data.isEmpty() && data.size() <= 4096, "Expected up to 4096 bytes of JSON.");
    QJsonParseError error;
    const auto parsed = QJsonDocument::fromJson(data, &error);
    require(error.error == QJsonParseError::NoError && parsed.isObject(), "Invalid JSON object.");
    const auto root = parsed.object();
    const auto args = root["args"].toObject();
    exactFields(root, {"schema", "id", "doc", "baseRevision", "op", "args"});
    exactFields(args, {"path", "value", "unit"});
    // QJsonObject normally keeps just the last occurrence of a duplicate key.
    // The schema has exactly two objects and no other structured values.
    int separators = 0;
    bool quoted = false, escaped = false;
    for (char c : data) {
        if (escaped) escaped = false;
        else if (quoted && c == '\\') escaped = true;
        else if (c == '"') quoted = !quoted;
        else if (!quoted && c == ':') ++separators;
    }
    require(separators == root.size() + args.size(), "Duplicate command field.");
    const auto id = root["id"].toString();
    require(!id.trimmed().isEmpty() && id.size() <= 128, "Expected a short command id.");
    require(root["schema"] == "zenix.command/1" && root["op"] == "parameter.set" &&
            args["path"] == "Pad.1.length", "Unsupported schema, operation or parameter.");
    require(!name.isEmpty() && root["doc"] == name, "Wrong document.");
    require(root["baseRevision"].toInteger(-1) == qint64(doc.revision()), "Revision conflict.");
    const auto unit = args["unit"].toString();
    const double scale = unit == "mm" ? 1 : unit == "cm" ? 10 :
                         unit == "m" ? 1000 : unit == "in" ? 25.4 : 0;
    require(scale > 0 && args["value"].isDouble(), "Expected a number with unit mm, cm, m or in.");
    auto p = doc.part();
    p.thickness = args["value"].toDouble() * scale;
    auto response = preview(doc, doc.preview(p));
    response["doc"] = name;
    response["id"] = id;
    return response;
}

Json selfTest() {
    QTemporaryDir tmp;
    require(tmp.isValid(), "Cannot create test directory.");
    const auto project = tmp.filePath("plate.zirex");
    const auto step = tmp.filePath("original.step");
    auto close = [](double a, double b) { return std::abs(a-b) < 1e-6; };
    Document doc;
    const auto original = build(doc.part());
    require(original.valid && original.faces == 6 && close(original.volume, 40000), "Plate test failed.");
    saveProject(nativePath(project), doc);
    auto current = loadProject(nativePath(project));
    const auto edit = current.suggest("Set thickness to 12mm");
    auto metrics = preview(current, edit);
    require(close(metrics["percentChange"].toDouble(), 20) &&
            close(metrics["volumeMm3"].toObject()["after"].toDouble(), 48000),
            "Preview test failed.");
    require(current.part() == Part{} && current.revision() == 0, "Preview modified the source.");
    const QByteArray request = R"({"schema":"zenix.command/1","id":"cmd-07","doc":"plate","baseRevision":0,"op":"parameter.set","args":{"path":"Pad.1.length","value":12,"unit":"mm"}})";
    const auto external = propose(current, "plate", request);
    require(external["volumeMm3"] == metrics["volumeMm3"], "Proposal disagrees with preview.");
    auto rejects = [](auto action) {
        try { action(); } catch (const std::exception&) { return; }
        throw std::runtime_error("Invalid request accepted.");
    };
    for (const auto& wrong : {QByteArray(request).replace("\"mm\"", "\"s\""),
                              QByteArray(request).replace("\"plate\"", "\"other\""),
                              QByteArray(request).replace(":0,", ":-1,"),
                              QByteArray(request).replace("\"value\":12", "\"value\":1,\"value\":12"),
                              QByteArray(request).replace("\"value\":12", "\"extra\":1,\"value\":12")})
        rejects([&] { propose(current, "plate", wrong); });
    rejects([&] { current.suggest("thickness -2"); });
    current.commit(edit);
    rejects([&] { propose(current, "plate", request); });
    saveProject(nativePath(project), current);
    current = loadProject(nativePath(project));
    require(current.part().thickness == 12, "Reload failed.");
    current.undo();
    require(current.part() == Part{}, "Undo failed.");
    Model restored{current, build(current.part())};
    saveAs(restored, step);
    const auto imported = openModel(step);
    require(!imported.doc && imported.geometry.valid && imported.geometry.solids == 1 &&
            close(imported.geometry.volume, 40000), "STEP roundtrip failed.");
    for (const QString ext : {"stl", "dxf", "svg", "glb", "scad", "3mf"}) {
        const auto file = tmp.filePath("part." + ext);
        saveAs(restored, file);
        require(QFileInfo(file).size() > 84, "Empty export.");
        rejects([&] { saveAs(restored, file); });
    }
    return {{"workflow", "passed"}, {"preview", metrics}, {"roundtrip", inspect(imported)}};
}

Json compareFits(const QStringList& args) {
    const bool save=args.first()=="fit-study-save";
    require(save?args.size()==5:(args.size()==3||args.size()==4),
            "Use fit-study INPUT.zasm REQUEST.json [OUT.csv|OUT.json] or fit-study-save INPUT.zasm REQUEST.json INDEX OUT.zasm.");
    require(suffix(args[1])=="zasm","Choose an assembly with named dimensions.");
    QFile file(args[2]);
    require(file.open(QIODevice::ReadOnly)&&file.size()>0&&file.size()<=65536,"Choose a request JSON file up to 64 KiB.");
    const auto doc=QJsonDocument::fromJson(file.read(65537));
    require(doc.isObject(),"Expected a fit study request object.");
    const auto request=doc.object();
    const auto values=request["values"].toArray();
    require(request.size()==5&&request.contains("holeId")&&request.contains("shaftId")&&
            request.contains("parameter")&&request.contains("settings")&&!values.isEmpty(),
            "Specify holeId, shaftId, parameter, values and settings.");
    if(args.size()>3){
        const QFileInfo target(args.last());
        require(!target.exists()&&!target.isSymLink(),"Output already exists. Choose a new path.");
    }
    const auto source=loadAssembly(args[1]);
    if(save){
        const int index=args[3].toInt();
        require(index>=1&&index<=values.size(),"Use the one-based index of an eligible design.");
        require(suffix(args.last())=="zasm","Save a candidate to a new .zasm file.");
        const auto verified=fitStudyCandidate(source,request,index);
        saveAssembly(verified,args.last());
        return {{"index",index},{"parameter",request["parameter"]},{"value",values.at(index-1)},
                {"output",args.last()}};
    }
    auto report=fitStudy(source,request);
    if(args.size()==4){
        exportFitStudy(report,args.last());
        report["output"]=args.last();
    }
    return report;
}

Json fit(QStringList args) {
    const bool scan=args.first()=="fits";
    const bool window=args.first()=="fit-window";
    Json request;
    if(!scan&&args.value(6)=="--settings"){
        QFile f(args.value(7));
        require(f.open(QIODevice::ReadOnly)&&f.size()>0&&f.size()<=65536,"Choose a settings JSON file up to 64 KiB.");
        const auto doc=QJsonDocument::fromJson(f.read(65537));
        require(doc.isObject(),"Expected settings as a JSON object.");
        request["settings"]=doc.object();
        args.remove(6,2);
    }
    if(window)require(request.contains("settings"),
        "Use fit-window INPUT.zasm HOLE_ID HOLE_FACE SHAFT_ID SHAFT_FACE --settings FILE.json [OUT.csv|OUT.json].");
    const int size=scan?2:6;
    require(args.size()==size||args.size()==size+1,
            "Use fits INPUT.zasm [OUT.json] or fit INPUT.zasm HOLE_ID HOLE_FACE SHAFT_ID SHAFT_FACE [--settings FILE.json] [OUT.csv|OUT.json].");
    if(!scan){
        request["holeId"]=args[2].toInt();request["holeFace"]=args[3].toInt();
        request["shaftId"]=args[4].toInt();request["shaftFace"]=args[5].toInt();
    }
    const auto a=loadAssembly(args[1]);
    const auto b=rebuild(a);
    Json result;
    if(scan)result=scanFits(a,b);
    else if(window)result=fitWindowReport(a,b,request);
    else result=fitReport(a,b,request);
    if(args.size()>size){
        const QFileInfo target(args.last());
        require(!target.exists()&&!target.isSymLink(),"Output already exists. Choose a new path.");
        if(window)exportFitWindow(result,args.last());
        else exportFit(result,args.last());
        result["output"]=args.last();
    }
    return result;
}

Json delta(QStringList args) {
    const bool local=args.value(6)=="--local";
    if(local)args.removeAt(6);
    require(args.size()>=6&&args.size()<=8,
            "Use delta INPUT BEFORE_ID CANDIDATE AFTER_ID TOLERANCE_MM [--local] [OUTPUT [added|removed|common]].");
    bool valid=false;
    const auto mm=args[5].toDouble(&valid);
    require(valid&&std::isfinite(mm)&&mm>=0&&mm<=1.e8,"Specify a tolerance from 0 to 100000000 mm.");
    const auto d=compareFiles(args[1],args[2].toInt(),args[3],args[4].toInt(),mm,local);
    auto result=d.report;
    if(args.size()>6){
        result["mimeType"]=exportRevision(d,args[6],args.value(7));
        result["output"]=args[6];
        if(args.size()==8)result["region"]=args[7];
    }
    return result;
}

Json caliper(const QStringList& args) {
    const bool listing=args.first()=="faces";
    require(listing?(args.size()==3||args.size()==5):(args.size()>=6&&args.size()<=9),
            "Use faces INPUT ID [FIRST COUNT] or caliper INPUT ID_A FACE_A ID_B FACE_B [NOMINAL_MM TOLERANCE_MM] [OUT.csv|OUT.json].");
    auto index=[&](int i){
        bool ok=false;
        int n=args[i].toInt(&ok);
        require(ok&&n>0,"Use positive integers for component IDs, face IDs and counts.");
        return n;
    };
    const auto a=sectionSource(args[1]);
    const auto b=rebuild(a);
    if(listing)return facePage(a,b,index(2),args.size()==5?index(3):1,args.size()==5?index(4):32);
    Json request{{"idA",index(2)},{"faceA",index(3)},{"idB",index(4)},{"faceB",index(5)}};
    if(args.size()>=8){
        bool ok=false;
        request["nominalMm"]=args[6].toDouble(&ok);
        require(ok,"Specify a nominal distance in mm.");
        request["toleranceMm"]=args[7].toDouble(&ok);
        require(ok,"Specify a symmetric tolerance in mm.");
    }
    auto result=inspectPair(a,b,request);
    if(args.size()%2){
        const QFileInfo target(args.last());
        require(!target.exists()&&!target.isSymLink(),"Output already exists. Choose a new path.");
        exportCaliper(result,args.last());
        result["output"]=args.last();
    }
    return result;
}

Json wall(QStringList args) {
    const bool surface=args.value(5)=="--surface";
    if(surface)args.removeAt(5);
    require(args.size() == 5 || args.size() == 6,
            "Use wall INPUT ID LOWER_MM UPPER_MM [--surface] [OUT.csv|OUT.json].");
    bool ok = false;
    const int id = args[2].toInt(&ok);
    require(ok && id >= 1 && id <= 96, "Choose a component number between 1 and 96.");
    const auto lower = args[3].toDouble(&ok);
    require(ok && std::isfinite(lower) && lower > 0, "Enter a positive lower thickness in mm.");
    const auto upper = args[4].toDouble(&ok);
    require(ok && std::isfinite(upper) && upper > lower && upper <= 100000,
            "Upper thickness must exceed the lower thickness and be at most 100000 mm.");
    const auto model = sectionSource(args[1]);
    require(id <= int(model.parts.size()), "Unknown component number.");
    const auto geometry = rebuild(model);
    const auto& name = model.parts.at(id-1).name;
    const auto analysis = (surface?analyzeSurfaceWall:analyzeWall)(*geometry.world.at(id-1), lower, upper);
    auto result = wallReport(analysis, id, name);
    if (args.size() == 6) {
        const QFileInfo target(args[5]);
        require(!target.exists() && !target.isSymLink(), "Output already exists. Choose a new path.");
        exportWall(analysis, id, name, args[5]);
        result["output"] = args[5];
    }
    return result;
}

Json draft(const QStringList& args) {
    require(args.size() == 7 || args.size() == 8,
            "Use draft INPUT ID DX DY DZ MIN_DEG [OUT.csv|OUT.json].");
    bool ok = false;
    const int id = args[2].toInt(&ok);
    require(ok && id >= 1 && id <= 96, "Choose a component number between 1 and 96.");
    auto scalar = [](const QString& text) {
        bool parsed = false;
        const auto value = text.toDouble(&parsed);
        require(parsed && std::isfinite(value), "Use finite numbers for the direction and draft angle.");
        return value;
    };
    const Vec direction{scalar(args[3]), scalar(args[4]), scalar(args[5])};
    const auto angle = scalar(args[6]);
    const auto model = sectionSource(args[1]);
    require(id <= int(model.parts.size()), "Unknown component number.");
    const auto geometry = rebuild(model);
    const auto& name = model.parts.at(id-1).name;
    const auto analysis = analyzeDraft(*geometry.world.at(id-1), direction, angle);
    auto result = draftReport(analysis, id, name);
    if (args.size() == 8) {
        const QFileInfo target(args[7]);
        require(!target.exists() && !target.isSymLink(), "Output already exists. Choose a new path.");
        exportDraft(analysis, id, name, args[7]);
        result["output"] = args[7];
    }
    return result;
}

Json dispatch(const QStringList& args) {
    const auto action = args.value(0);
    if (action == "fit-study" || action == "fit-study-save") return compareFits(args);
    if (action == "fit" || action == "fits" || action == "fit-window") return fit(args);
    if (action == "delta") return delta(args);
    if (action == "faces" || action == "caliper") return caliper(args);
    if (action == "wall") return wall(args);
    if (action == "draft") return draft(args);
    if (action == "assembly") return assemblyCli(args.mid(1));
    if ((action == "inspect" || action == "convert") && suffix(args.value(1))=="zasm")
        return assemblyCli(args);
    if (action == "version" && args.size() == 1)
        return {{"product", "Zerix"}, {"version", "0.27.0"}, {"protocol", "zenix.command/1"}};
    if ((action == "help" || action == "--help") && args.size() == 1) return {{"usage", usage}};
    if (action == "self-test" && args.size() == 1) return selfTest();
    if (action == "inspect" && args.size() == 2) return inspect(openModel(args[1]));
    if (action == "create" && args.size() >= 2) {
        const auto part = parsePart(args.mid(2));
        Model m{Document(part), build(part)};
        saveAs(m, args[1]);
        auto result = inspect(m);
        result["output"] = args[1];
        return result;
    }
    if (action == "convert" && args.size() == 3) {
        const auto m = openModel(args[1]);
        saveAs(m, args[2]);
        return {{"output", args[2]}, {"source", inspect(m)}};
    }
    if ((action == "preview" && args.size() == 3) || (action == "propose" && args.size() == 2)) {
        require(suffix(args[1]) == "zirex", "Preview requires a native Zerix project.");
        const auto doc = loadProject(nativePath(args[1]));
        if (action == "preview") return preview(doc, doc.suggest(args[2].toStdString()));
        QByteArray data;
        char c;
        while (data.size() <= 4096 && std::cin.get(c)) data.append(c);
        return propose(doc, QFileInfo(args[1]).completeBaseName(), data);
    }
    throw std::runtime_error(usage);
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    Json result;
    int status = 0;
    try {
        zx::configureResources();
        result = dispatch(app.arguments().mid(1));
        result["ok"] = true;
    } catch (const std::exception& e) {
        result = Json{{"ok", false}, {"error", QString::fromUtf8(e.what())}};
        status = 1;
    }
    std::cout << QJsonDocument(result).toJson(QJsonDocument::Compact).constData() << '\n';
    return status;
}
