#include "Agent.h"
#include "adapters/Assembly.h"
#include "adapters/Parameters.h"
#include "adapters/Alignment.h"
#include "adapters/Translation.h"
#include "adapters/Rotation.h"
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>
#include <utility>
#include <stdexcept>

namespace zx::ai {
namespace {
constexpr int limit = 96;
const QStringList mates{"Origin", "Stack", "FlangeHole", "Fixed", "Hinge", "Slider"};
const QStringList anchors{"Origin", "Center", "Top", "Bottom", "Left", "Right", "Front",
                          "Back", "Hole", "HoleTop", "Shoulder", "Inlet", "Outlet"};

void require(bool valid, const QString& error) {
    if (!valid) throw std::runtime_error(error.toStdString());
}

QStringList rules() {
    QStringList names;
    for (int i = 0; i <= int(Rule::Length); ++i) names << ruleName(Rule(i));
    return names;
}

Json range(Json type, double lo, double hi) {
    type["minimum"] = lo;
    type["maximum"] = hi;
    return type;
}

Json nameField() {
    auto field = str();
    field["minLength"] = 1;
    field["maxLength"] = 120;
    return field;
}

QString name(const QJsonValue& value) {
    auto text = value.toString();
    for (auto c : text) require(c.unicode() >= 32, "Control characters in a name.");
    text = text.trimmed();
    require(!text.isEmpty() && text.size() <= 120, "Use a name with 1 to 120 characters.");
    return text;
}

// The same field descriptors drive tool discovery, catalog defaults, patches
// and definition readback. The OCCT builders still enforce geometric limits.
struct Dimension {
    const char* key;
    double Feature::*member;
    const char* meaning;
    double low = 0, high = 10000;
};
constexpr Dimension dimensions[]{
    {"length", &Feature::length, "First Sheet straight, plate length, outer diameter, bolt shank diameter, nut across flats or Loft base X diameter.", .1},
    {"width", &Feature::width, "Sheet width, plate width or Loft base Y diameter.", .1},
    {"height", &Feature::height, "Sheet thickness (up to 100 mm), body height, gear face width or bolt shank length.", .1},
    {"kFactor", &Feature::kFactor, "Sheet neutral axis fraction from inside face. Calibrate for your tooling.", 0, .5},
    {"fillet", &Feature::fillet, "Plate corner radius."},
    {"bore", &Feature::bore, "Axial bore diameter. Zero for solid stock."},
    {"diameter", &Feature::diameter, "Pattern hole diameter."},
    {"pitch", &Feature::pitch, "Plate hole spacing or hole circle diameter."},
    {"hub", &Feature::hub, "Hub or shoulder diameter, bolt head across flats."},
    {"rise", &Feature::rise, "Added hub, shoulder or bolt head height."},
    {"module", &Feature::module, "Spur gear module.", .1, 50},
    {"sweep", &Feature::sweep, "Revolution angle in degrees.", 1, 360},
    {"midX", &Feature::midX, "Middle X diameter.", .1},
    {"midY", &Feature::midY, "Middle Y diameter.", .1},
    {"endX", &Feature::endX, "Outlet X diameter.", .1},
    {"endY", &Feature::endY, "Outlet Y diameter.", .1},
    {"shiftX", &Feature::shiftX, "Outlet X displacement.", -10000},
    {"shiftY", &Feature::shiftY, "Outlet Y displacement.", -10000},
    {"twist", &Feature::twist, "Outlet rotation in degrees.", -60, 60},
    {"wall", &Feature::wall, "Inset of each section radius. Zero makes a solid."}
};

QStringList fields(Kind kind) {
    switch (kind) {
    case Kind::Plate: return {"length","width","height","fillet","count","diameter","pitch"};
    case Kind::Cylinder:
    case Kind::Nut: return {"length","height","bore"};
    case Kind::Flange: return {"length","height","bore","hub","rise","count","diameter","pitch"};
    case Kind::Shaft: return {"length","height","bore","hub","rise"};
    case Kind::Bolt: return {"length","height","hub","rise"};
    case Kind::Gear: return {"count","module","height","bore","webHoles","diameter","pitch"};
    case Kind::Sketch: return {"points","constraints","height"};
    case Kind::Lathe: return {"points","constraints","sweep"};
    case Kind::Loft: return {"length","width","height","midX","midY","endX","endY","shiftX","shiftY","twist","wall"};
    case Kind::Sheet: return {"length","width","height","kFactor","bends"};
    case Kind::Step: return {};
    }
    throw std::runtime_error("Feature has no automation schema.");
}

Json shapeSchema() {
    auto types = kinds();
    types.removeAll("STEP");
    auto vertex = range(integer("1-based vertex index."), 1, 256);
    auto constraint = object({
        {"rule", str("FixX/Y require a=b. Deltas are B minus A.", rules())},
        {"a", vertex}, {"b", vertex},
        {"value", range(num("Required except Horizontal/Vertical, which use zero."), -30000, 30000)}
    }, {"rule", "a", "b"});
    auto bends = array(object({
        {"angle", range(num("Signed turn in degrees, magnitude 1..175. Positive bends towards +Z from +X."),-175,175)},
        {"radius", range(num("Inside radius in mm."),.1,1000)},
        {"length", range(num("Tangent straight after this bend in mm."),.1,10000)}
    }, {"angle", "radius", "length"}), 1, 12);
    bends["description"]="Ordered Sheet bends about parallel axes. Replaces the complete sequence.";
    auto points = array(array(range(num(), -10000, 10000), 2, 2), 3, 256);
    points["description"] = "Closed polygon [x,y] or Lathe [radius,z]. Omit repeated closing point.";
    Json props{
        {"kind", str("Required for new primitives. See zerix_catalog for applicable fields and defaults.", types)},
        {"count", range(integer("Plate or flange holes (0-64), gear teeth (12-96)."), 0, 96)},
        {"webHoles", range(integer("Gear web holes."), 0, 64)},
        {"bends", bends}, {"points", points}, {"constraints", array(constraint, 0, 512)}
    };
    for (const auto& d : dimensions) props[d.key] = range(num(d.meaning), d.low, d.high);
    return object(props);
}

Json partSchema(bool edit) {
    auto xyz = array(range(num(), -1e6, 1e6), 3, 3);
    auto angles = xyz;
    xyz["description"] = "XYZ offset in the parent frame, mm.";
    angles["description"] = "XYZ degrees, applied as Rz Ry Rx.";
    auto hole = range(integer("1-based hole index."), 1, 64);
    auto travel = range(num("Hinge degrees or Slider mm."), -1e6, 1e6);
    auto color = str("Six hexadecimal digits, e.g. 297abd.");
    color["pattern"] = "^[0-9a-fA-F]{6}$";
    color["maxLength"] = 6;
    int lastEarlier = (edit ? 2*limit : limit)-1;
    Json props{
        {"name", nameField()}, {"shape", shapeSchema()},
        {"copyId", range(integer("Append an independent copy of an earlier part before applying overrides."), 1, lastEarlier)},
        {"import", str("Workspace STEP, STP or .zirex file instead of shape.")},
        {"rgb", color},
        {"density", range(num("Density in g/cm³."), .001, 30)},
        {"offset", xyz}, {"angles", angles},
        {"parentId", range(integer("Earlier part ID. 0 is world."), 0, lastEarlier)},
        {"mate", str("Origin if omitted on new parts. Other mates require a parent.", mates)},
        {"target", anchorField("Parent anchor for Fixed, Hinge or Slider.")},
        {"source", anchorField("Child anchor for Fixed, Hinge or Slider.")},
        {"hole", hole}, {"sourceHole", hole},
        {"axis", str("Parent local axis.", {"X","Y","Z"})},
        {"lower", travel}, {"upper", travel}, {"travel", travel}
    };
    if (edit) props["id"] = range(integer("1-based original ID. Omit to append."), 1, limit);
    return object(props);
}

Json shapeData(const Feature& f) {
    auto allowed = fields(f.kind);
    Json shape{{"kind", kinds().at(int(f.kind))}};
    for (const auto& d : dimensions)
        if (allowed.contains(d.key)) shape[d.key] = f.*(d.member);
    if (f.kind == Kind::Sheet) shape["bends"] = bendRows(f);
    if (allowed.contains("count")) shape["count"] = f.count;
    if (allowed.contains("webHoles")) shape["webHoles"] = f.webHoles;
    if (isProfile(f.kind)) {
        QJsonArray vertices, constraints;
        for (auto p : f.points) vertices.append(QJsonArray{p.x, p.y});
        for (auto r : f.constraints) {
            constraints.append(Json{{"rule", ruleName(r.rule)}, {"a", r.a+1},
                                    {"b", r.b+1}, {"value", r.value}});
        }
        shape["points"] = vertices;
        shape["constraints"] = constraints;
    }
    return shape;
}

void patchShape(Feature& f, const Json& patch) {
    const auto allowed = fields(f.kind);
    for (const auto& key : patch.keys())
        require(key == "kind" || allowed.contains(key),
                QString("Field '%1' does not apply to %2. See zerix_catalog.")
                    .arg(key, kinds().at(int(f.kind))));
    for (const auto& d : dimensions)
        if (patch.contains(d.key)) f.*(d.member) = patch[d.key].toDouble();
    if (patch.contains("bends")) readBends(f,patch["bends"]);
    if (patch.contains("count")) f.count = patch["count"].toInt();
    if (patch.contains("webHoles")) f.webHoles = patch["webHoles"].toInt();
    if (patch.contains("points")) {
        f.points.clear();
        for (auto item : patch["points"].toArray()) {
            auto point = item.toArray();
            f.points.push_back({point.at(0).toDouble(), point.at(1).toDouble()});
        }
    }
    if (patch.contains("constraints")) {
        f.constraints.clear();
        const auto names = rules();
        for (auto item : patch["constraints"].toArray()) {
            auto row = item.toObject();
            auto rule = Rule(names.indexOf(row["rule"].toString()));
            require(rule == Rule::Horizontal || rule == Rule::Vertical || row.contains("value"),
                    "A dimensional sketch constraint requires value.");
            f.constraints.push_back({rule, row["a"].toInt()-1, row["b"].toInt()-1, row["value"].toDouble()});
        }
    }
    if (isProfile(f.kind)) f.points = solveSketch(f.points, f.constraints).points;
}

QString hexColor(unsigned value) {
    return QString("%1").arg(value, 6, 16, QChar('0'));
}

Json partData(const Component& part) {
    Json row{{"name", part.name}, {"shape", shapeData(part.shape)},
             {"rgb", hexColor(part.rgb)}, {"density", part.density},
             {"offset", QJsonArray{part.offset.x, part.offset.y, part.offset.z}},
             {"angles", QJsonArray{part.angles.x, part.angles.y, part.angles.z}},
             {"parentId", part.parent+1}, {"mate", mates.at(part.mate)}};
    if (part.mate >= 3) {
        row["target"] = part.target;
        row["source"] = part.source;
    }
    if (part.mate == 2 || (part.mate >= 3 && part.target.startsWith("Hole")))
        row["hole"] = part.hole+1;
    if (part.mate >= 3 && part.source.startsWith("Hole")) row["sourceHole"] = part.sourceHole+1;
    if (part.mate >= 4) {
        row["axis"] = part.axis;
        row["lower"] = part.lower;
        row["upper"] = part.upper;
        row["travel"] = part.travel;
    }
    return row;
}

Json catalog(Context&, const Json&) {
    QJsonArray presets;
    for (int i = 0; i < kinds().size(); ++i) {
        if (Kind(i) == Kind::Step) continue;
        const auto part = preset(Kind(i));
        presets.append(Json{{"shape", shapeData(part.shape)}, {"density", part.density},
                            {"rgb", hexColor(part.rgb)}});
    }
    return {{"presets", presets}, {"mates", QJsonArray::fromStringList(mates)},
            {"anchors", QJsonArray::fromStringList(anchors)},
            {"cutAnchors","Use CutTop.<key> or CutFloor.<key> for the local center at the original stock top or tool floor. Discover enabled keys with zerix_features."},
            {"constraintRules", QJsonArray::fromStringList(rules())},
            {"units", "Millimetres, degrees, g/cm³. All IDs, holes and vertices start at 1. Parent ID 0 is world."},
            {"placement", "Parent must precede child. Stack places the local origin on top. Fixed/Hinge/Slider align the child source point (Bottom) to parent target (Top) plus offset. Hinge defaults to Z, Slider to X. Local joint limits default to 0..90."},
            {"holes", "Hole and HoleTop use hole on the parent or sourceHole on the child, default 1. Plate, Flange and Gear patterns only. FlangeHole places the origin on a flange hole at its base."},
            {"sheet", "Sheet starts at its first edge mid-thickness, tangent +X. Width along Y, centered. Height is thickness. One to twelve signed turns in XZ, each followed by a tangent straight. Use zerix_unfold for stock length and bend centers."},
            {"profiles", "Sketch uses XY. Lathe uses radius and Z. Vertices close automatically. Constraints stay attached to vertex numbers."},
            {"import", "Use import with a workspace .step, .stp or .zirex instead of shape. STEP stays embedded."}};
}

Assembly load(Context& ctx, const Json& args) {
    QString file = args["input"].toString();
    require(file.endsWith(".zasm", Qt::CaseInsensitive), "Use a .zasm assembly.");
    return loadAssembly(ctx.input(file));
}

Vec triple(const QJsonValue& value) {
    const auto a = value.toArray();
    return {a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble()};
}

QString transformKey(const Json& args) {
    QString key;
    for (auto name : {"translation", "rotation", "alignment"}) {
        if (!args.contains(name)) continue;
        require(key.isEmpty(), "Send only one translation, rotation or alignment.");
        key = name;
    }
    return key;
}

const QStringList planeNames{"min", "center", "max"};
const QStringList alignmentAxes{"X", "Y", "Z"};

Alignment alignmentRules(const Json& move) {
    Alignment rules{};
    for (int i=0; i<3; ++i) {
        const auto& axis = alignmentAxes[i];
        if (!move.contains(axis)) continue;
        const auto row = move[axis].toObject();
        rules[i] = {int(planeNames.indexOf(row["source"].toString())),
                    int(planeNames.indexOf(row["target"].toString())), row["gapMm"].toDouble()};
    }
    return rules;
}

// Both preview and publication rebuild a private copy against the same
// input. The existing definition fields still describe the original model.
std::pair<Build, Json> transformComponent(Assembly& assembly, const QString& key, const Json& move,
                                          bool preview) {
    const int index = move["id"].toInt()-1;
    const auto frame = move["frame"].toString("world");
    const auto before = rebuild(assembly);
    require(index >= 0 && index < int(assembly.parts.size()), "Unknown component ID.");
    auto& part = assembly.parts[index];
    const auto original = part.offset;
    const auto xyz = [](Vec v) { return QJsonArray{v.x, v.y, v.z}; };
    Json summary{{"id", index+1}, {"frame", frame}, {"parentId", part.parent+1},
                 {"beforeParentOffsetMm", xyz(original)}};
    Alignment rules{};
    const int target = move["targetId"].toInt()-1;
    if (key == "alignment") {
        rules = alignmentRules(move);
        part = alignedComponent(assembly,before,index,target,rules);
        summary["targetId"] = target+1;
    } else if (key == "rotation") {
        const auto pivot = move["pivot"].toString("attachment");
        const auto axis = move["axis"].toString();
        const int which = QStringList{"X","Y","Z"}.indexOf(axis);
        const double degrees = move["degrees"].toDouble();
        require(which >= 0 && std::remainder(degrees,360.) != 0.,
                "Choose a rotation axis and a nonzero angle other than a full turn.");
        summary["degrees"] = degrees;
        summary["axis"] = axis;
        summary["pivot"] = pivot;
        summary["worldPivotMm"] = xyz(rotationPivot(assembly,before,index,pivot));
        summary["worldAxis"] = xyz(rotationAxes(assembly,before,index,frame)[which]);
        summary["beforeAnglesDeg"] = xyz(part.angles);
        part = rotatedComponent(assembly,before,index,frame,pivot,which,degrees);
        summary["anglesDeg"] = xyz(part.angles);
    } else {
        const auto delta = triple(move["deltaMm"]);
        part = translatedComponent(assembly,before,index,delta,frame == "world");
        require(original.x != part.offset.x || original.y != part.offset.y || original.z != part.offset.z,
                "Choose a nonzero translation that changes the offset.");
        summary["deltaMm"] = xyz(delta);
    }
    auto after = rebuild(assembly, &before);
    const auto start = before.poses[index].origin, end = after.poses[index].origin;
    QJsonArray moved;
    for (int i = 0; i < int(assembly.parts.size()); ++i) {
        const auto& a = before.poses[i];
        const auto& b = after.poses[i];
        // A part on the axis may turn in place without changing its origin.
        if (a.rotation != b.rotation || a.origin.x != b.origin.x ||
            a.origin.y != b.origin.y || a.origin.z != b.origin.z) moved.append(i+1);
    }
    if (key == "alignment") {
        summary["alreadyAligned"] = moved.empty();
        for (int i=0; i<3; ++i) {
            const auto& rule = rules[i];
            if (rule.source < 0) continue;
            const double from = alignmentPlane(*before.world[index],i,rule.source);
            const double to = alignmentPlane(*before.world[target],i,rule.target);
            const double placed = alignmentPlane(*after.world[index],i,rule.source);
            summary[alignmentAxes[i]] = Json{
                {"source", planeNames[rule.source]}, {"target", planeNames[rule.target]},
                {"gapMm", rule.gap}, {"targetMm", to}, {"beforeSourceMm", from},
                {"afterSourceMm", placed}, {"actualGapMm", placed-to}
            };
        }
        require(preview || moved.contains(index+1), "The component is already aligned.");
    } else {
        require(moved.contains(index+1), "Transform is too small to change this world pose.");
    }
    summary["movedIds"] = moved;
    summary["parentOffsetMm"] = xyz(part.offset);
    summary["beforeOriginMm"] = xyz(start);
    summary["afterOriginMm"] = xyz(end);
    summary["worldDeltaMm"] = xyz({end.x-start.x, end.y-start.y, end.z-start.z});
    return {std::move(after), std::move(summary)};
}

Json definition(Context& ctx, const Json& args) {
    auto assembly = load(ctx, args);
    int id = args["id"].toInt();
    require(id <= int(assembly.parts.size()), "Unknown component ID.");
    QJsonArray parts;
    for (int i = 0; i < int(assembly.parts.size()); ++i) {
        if (id && id != i+1) continue;
        auto row = partData(assembly.parts[i]);
        if (!assembly.parts[i].shape.cuts.empty()) row["cuts"] = cutRows(assembly.parts[i].shape);
        if (!assembly.parts[i].bindings.empty()) row["bindings"] = bindingRows(assembly.parts[i]);
        row["id"] = i+1;
        parts.append(row);
    }
    Json result{{"title", assembly.title}, {"parts", parts}};
    if (!assembly.parameters.empty()) result["parameters"] = parameterRows(assembly);
    if (const auto key = transformKey(args); !key.isEmpty()) {
        const auto move = args[key].toObject();
        require(!id || id == move["id"].toInt(), "Use the same component ID for definition and transform.");
        result[key] = transformComponent(assembly,key,move,true).second;
    }
    return result;
}

void patchComponent(Context& ctx, Component& part, const Json& changes, bool fresh) {
    if (changes.contains("import")) {
        require(!changes.contains("shape"), "Use import or shape, not both.");
        require(part.shape.cuts.empty(), "Remove the cut history with zerix_machine before replacing stock.");
        require(part.bindings.empty(), "Remove dimension bindings with zerix_configure before importing a replacement.");
        auto file = changes["import"].toString();
        auto ext = QFileInfo(file).suffix().toLower();
        require(ext == "step" || ext == "stp" || ext == "zirex", "Import a .step, .stp or .zirex file.");
        auto imported = ext == "zirex" ? fromProject(ctx.input(file)) : embedStep(ctx.input(file));
        if (fresh) part = std::move(imported);
        else {
            part.shape = std::move(imported.shape);
            part.step = std::move(imported.step);
        }
    } else {
        const auto shape = changes["shape"].toObject();
        require(!fresh || shape.contains("kind"), "A new component needs shape.kind, copyId or import.");
        if (shape.contains("kind")) {
            int k = kinds().indexOf(shape["kind"].toString());
            require(k >= 0 && Kind(k) != Kind::Step, "Choose a primitive from zerix_catalog or use import.");
            if (fresh) part = preset(Kind(k));
            else if (part.shape.kind != Kind(k)) {
                require(part.shape.cuts.empty(), "Remove the cut history with zerix_machine before changing shape kind.");
                require(part.bindings.empty(), "Unbind dimensions with zerix_configure before changing shape kind.");
                part.shape = preset(Kind(k)).shape;
                part.step.clear();
            }
        }
        if (changes.contains("shape")) {
            require(!shape.isEmpty(), "Choose one or more shape properties.");
            if (hasLinkedConstraints(part))
                require(!shape.contains("points") && !shape.contains("constraints"),
                        "Unlink sketch dimensions before replacing vertices or constraints. Use zerix_configure to resize.");
            patchShape(part.shape, shape);
        }
    }
    if (changes.contains("name")) part.name = name(changes["name"]);
    if (changes.contains("density")) part.density = changes["density"].toDouble();
    if (changes.contains("rgb")) part.rgb = changes["rgb"].toString().toUInt(nullptr, 16);
    if (changes.contains("offset")) part.offset = triple(changes["offset"]);
    if (changes.contains("angles")) part.angles = triple(changes["angles"]);
    if (changes.contains("parentId")) part.parent = changes["parentId"].toInt()-1;
    if (changes.contains("mate")) {
        int next = mates.indexOf(changes["mate"].toString());
        if (next != part.mate && next >= 4) {
            part.axis = next == 4 ? "Z" : "X";
            part.lower = part.travel = 0;
            part.upper = 90;
        }
        part.mate = next;
    }
    require(part.mate >= 3 || (!changes.contains("target") && !changes.contains("source")),
            "Anchors need a Fixed, Hinge or Slider mate.");
    if (changes.contains("target")) part.target = changes["target"].toString();
    if (changes.contains("source")) part.source = changes["source"].toString();
    if (changes.contains("hole")) {
        require(part.mate == 2 || (part.mate >= 3 && part.target.startsWith("Hole")),
                "Use hole with FlangeHole or target Hole/HoleTop.");
        part.hole = changes["hole"].toInt()-1;
    }
    if (changes.contains("sourceHole")) {
        require(part.mate >= 3 && part.source.startsWith("Hole"), "Use sourceHole with source Hole/HoleTop.");
        part.sourceHole = changes["sourceHole"].toInt()-1;
    }
    if (part.mate < 4) {
        for (auto key : {"axis", "lower", "upper", "travel"})
            require(!changes.contains(key), QString("%1 requires a Hinge or Slider.").arg(key));
    }
    if (changes.contains("axis")) part.axis = changes["axis"].toString();
    if (changes.contains("lower")) part.lower = changes["lower"].toDouble();
    if (changes.contains("upper")) part.upper = changes["upper"].toDouble();
    if (changes.contains("travel")) part.travel = changes["travel"].toDouble();
}

} // namespace

Json anchorField(QString description) {
    auto field=str(description+" Choose "+anchors.join(", ")+", CutTop.<key> or CutFloor.<key>.");
    field["pattern"]="^("+anchors.join("|")+"|Cut(Top|Floor)[.][A-Za-z_][A-Za-z0-9_]{0,31})$";
    return field;
}

// Called by every assembly tool using assemblyStats(), including operations
// which delegate to the CLI. Keep storage and legacy CLI indices untouched.
Json designStats(Json stats) {
    auto parts = stats["parts"].toArray();
    for (int i = 0; i < parts.size(); ++i) {
        auto row = parts.at(i).toObject();
        int mate = row["mate"].toInt();
        row["mate"] = mates.at(mate);
        if (mate == 2 || row.value("target").toString().startsWith("Hole"))
            row["hole"] = row["hole"].toInt()+1;
        else row.remove("hole");
        if (row.value("source").toString().startsWith("Hole"))
            row["sourceHole"] = row["sourceHole"].toInt()+1;
        else row.remove("sourceHole");
        if (row.contains("constraints")) {
            auto values = row["constraints"].toArray();
            for (int j = 0; j < values.size(); ++j) {
                auto rule = values.at(j).toObject();
                rule["a"] = rule["a"].toInt()+1;
                rule["b"] = rule["b"].toInt()+1;
                values[j] = rule;
            }
            row["constraints"] = values;
        }
        parts[i] = row;
    }
    stats["parts"] = parts;
    return stats;
}

namespace {
Json design(Context& ctx, const Json& args) {
    QString file = args["output"].toString();
    require(file.endsWith(".zasm", Qt::CaseInsensitive), "Output must use .zasm.");
    const auto path = ctx.output(file);
    Assembly assembly = args.contains("input") ? load(ctx, args) : Assembly{};
    if (const auto key = transformKey(args); !key.isEmpty()) {
        require(!args.contains("parts") && !args.contains("remove") && !args.contains("title"),
                "Send a transform separately from parts, remove and title.");
        auto [built, summary] = transformComponent(assembly,key,args[key].toObject(),false);
        auto result = designStats(assemblyStats(assembly, built));
        result[key] = summary;
        saveAssembly(assembly, path);
        return result;
    }
    if (args.contains("title")) assembly.title = name(args["title"]);

    // Resolve every reference before erasing components. An edit that
    // removes an attached parent must also remove or reparent its children.
    const int original = int(assembly.parts.size());
    const auto changes = args["parts"].toArray();
    QSet<int> removed, updated;
    for (auto item : args["remove"].toArray()) {
        int id = item.toInt();
        require(id <= original && !removed.contains(id), "Remove each existing component at most once.");
        removed.insert(id);
    }
    require(!changes.isEmpty() || !removed.empty() || args.contains("title"), "No edit requested.");
    qint64 embedded = 0;
    for (int i = 0; i < original; ++i)
        if (!removed.contains(i+1)) embedded += assembly.parts[i].step.size();

    for (int i = 0; i < changes.size(); ++i) {
        try {
            const auto part = changes.at(i).toObject();
            int id = part["id"].toInt();
            int copyId = part["copyId"].toInt();
            require(!copyId || (!id && !part.contains("import") && copyId <= int(assembly.parts.size())),
                    "copyId requires an earlier part and cannot be combined with id or import.");
            if (id) {
                require(id <= original && !updated.contains(id) && !removed.contains(id),
                        "Update each existing, retained ID at most once.");
                require(part.size() > 1, "Missing component changes.");
                updated.insert(id);
                embedded -= assembly.parts[id-1].step.size();
            } else {
                require(int(assembly.parts.size()) - removed.size() < limit, "Maximum 96 components.");
                assembly.parts.emplace_back();
            }
            auto& target = id ? assembly.parts[id-1] : assembly.parts.back();
            if (copyId) target = assembly.parts[copyId-1];
            patchComponent(ctx, target, part, !id && !copyId);
            embedded += target.step.size();
            require(embedded <= 48*1024*1024, "Embedded STEP data exceeds the 64 MiB assembly limit.");
        } catch (const std::exception& e) {
            throw std::runtime_error(QString("Part request %1: %2").arg(i+1).arg(QString::fromUtf8(e.what())).toStdString());
        }
    }
    std::vector<int> index(assembly.parts.size(), -1);
    std::vector<Component> retained;
    for (int i = 0; i < int(assembly.parts.size()); ++i) {
        if (removed.contains(i+1)) continue;
        auto& part = assembly.parts[i];
        if (part.parent >= 0) {
            require(part.parent < i && index[part.parent] >= 0,
                    QString("Component %1 needs an earlier, retained parent.").arg(i+1));
            part.parent = index[part.parent];
        }
        index[i] = int(retained.size());
        retained.push_back(std::move(part));
    }
    assembly.parts = std::move(retained);
    auto built = rebuild(assembly);
    auto result = designStats(assemblyStats(assembly, built));
    saveAssembly(assembly, path);
    return result;
}
} // namespace

void addDesign(Registry& r) {
    auto input = str("Existing workspace .zasm file.");
    auto output = str("New workspace .zasm file.");
    r.add("zerix_catalog", "List native parametric feature defaults, fields, mates, anchors and units.",
          object(), false, catalog);
    const auto translation = object({
        {"id", range(integer("One-based component ID to translate with its descendants."), 1, limit)},
        {"frame", str("Axes for the displacement. Default world. Parent axes include the parent's rotation.", {"world", "parent"})},
        {"deltaMm", array(num("Relative displacement in mm, ordered X, Y, Z. Final parent offset must stay within +/- 1e6 mm on each axis."), 3, 3)}
    }, {"id", "deltaMm"});
    const auto rotation = object({
        {"id", range(integer("One-based component ID to rotate with its descendants."), 1, limit)},
        {"frame", str("Use world (default), parent or initial component axes.", {"world", "parent", "local"})},
        {"pivot", str("Use the source attachment (default), world bounding box center or component origin.",
                      {"attachment", "center", "origin"})},
        {"axis", str("Positive axis in the selected frame.", {"X", "Y", "Z"})},
        {"degrees", range(num("Signed right-handed angle. Exclude zero and multiples of 360."), -1e6, 1e6)}
    }, {"id", "axis", "degrees"});
    const auto axisRule = object({
        {"source", str("Moving component world bounding plane.", planeNames)},
        {"target", str("Reference component world bounding plane.", planeNames)},
        {"gapMm", range(num("Signed source coordinate minus target coordinate in mm. Default 0."), -1e6, 1e6)}
    }, {"source", "target"});
    const auto alignment = object({
        {"id", range(integer("One-based moving component ID. Descendants follow."), 1, limit)},
        {"targetId", range(integer("Stationary reference component outside the moving subtree."), 1, limit)},
        {"X", axisRule}, {"Y", axisRule}, {"Z", axisRule}
    }, {"id", "targetId"});
    r.add("zerix_definition", "Read editable assembly parameters, appearance and joints. IDs start at 1. Embedded STEP payloads are omitted. Preview one translation, rotation or alignment to get parent offset, world origins and movedIds. Alignment requires at least one of X, Y, Z and returns world bounding plane coordinates, actualGapMm per axis and alreadyAligned. For rotation also returns worldPivotMm, worldAxis and anglesDeg. The parts array retains its original values. If supplied, id must match the transform ID.",
          object({{"input", input}, {"id", range(integer("Optional component ID."), 1, limit)},
                  {"translation", translation}, {"rotation", rotation}, {"alignment", alignment}}, {"input"}),
          false, definition);
    r.add("zerix_design", "Build an editable assembly from ordered parts. Each needs shape.kind, copyId or import. See zerix_catalog for defaults. IDs, holes and vertices start at 1. Units are mm and degrees.",
          object({{"output", output}, {"title", nameField()}, {"parts", array(partSchema(false), 1, limit)}},
                 {"output", "parts"}), true, design);
    r.add("zerix_edit", "Rebuild a new assembly copy. Patch by original id, append without id, remove by original IDs last. Earlier appended parents are numbered after original parts. Use zerix_configure for linked fields. Changing shape.kind resets shape defaults. Profile arrays replace the supplied field. Retained children require a retained parent. Alternatively send a translation, rotation or alignment as the only edit to move a component and its descendants. Alignment translates world bounding planes on one or more axes X, Y, Z. Omitted axes stay fixed. Already aligned edits are rejected. Use the inputSha256 from zerix_definition as expectedSha256.",
          object({{"input", input}, {"output", output}, {"title", nameField()}, {"translation", translation}, {"rotation", rotation}, {"alignment", alignment},
                  {"parts", array(partSchema(true), 1, limit)},
                  {"remove", array(range(integer(), 1, limit), 1, limit)}}, {"input", "output"}),
          true, design);
}

} // namespace zx::ai
