#include "Kernel.h"
#include "ports/Geometry.h"
#include "core/ValidatePart.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Message.hxx>
#include <Message_Messenger.hxx>
#include <Poly_Triangulation.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Solid.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_MapOfShape.hxx>
#include <gp_Ax2.hxx>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace zx {



namespace {
namespace fs = std::filesystem;
constexpr double deflectionMm = 0.05;
constexpr double angleRad = 0.15;
constexpr std::size_t maxTriangles = 1'000'000;

// OCCT STEP transfer uses process-wide translator settings and loggers.
// Keep the default console printer away from machine-readable CLI output.
template<class F>
auto withKernel(F operation) {
    static const auto quiet = [] {
        Message::DefaultMessenger()->ChangePrinters().Clear();
        return true;
    }();
    (void)quiet;
    try {
        return operation();
    } catch (const Standard_Failure& e) {
        const auto* detail = e.GetMessageString();
        throw std::runtime_error(std::string("Geometry engine: ") +
                                 (detail ? detail : "operation failed"));
    }
}
std::mutex translatorMutex;

TopoDS_Shape cylinder(double x, double y, double z, double radius, double height) {
    gp_Ax2 axis(gp_Pnt(x,y,z), gp_Dir(0,0,1));
    return BRepPrimAPI_MakeCylinder(axis, radius, height).Shape();
}

TopoDS_Shape pad(const Part& p) {
    if (p.profile == Part::Profile::Cylinder) {
        const double r = p.length / 2;
        return cylinder(r, r, 0, r, p.thickness);
    }
    const TopoDS_Shape box = BRepPrimAPI_MakeBox(p.length, p.width, p.thickness).Shape();
    if (p.fillet == 0) return box;
    // Select four vertical edges by direction, never by enumeration order.
    TopTools_IndexedMapOfShape edges;
    TopExp::MapShapes(box, TopAbs_EDGE, edges);
    BRepFilletAPI_MakeFillet fillet(box);
    for (int i = 1; i <= edges.Extent(); ++i) {
        const auto& edge = TopoDS::Edge(edges(i));
        const gp_Dir dir = BRepAdaptor_Curve(edge).Line().Direction();
        if (std::abs(dir.Z()) > 0.999999) fillet.Add(p.fillet, edge);
    }
    fillet.Build();
    if (!fillet.IsDone()) throw std::runtime_error("Corner fillet failed");
    return fillet.Shape();
}

TopoDS_Shape cutPattern(const TopoDS_Shape& base, const Part& p) {
    if (p.holes == 0) return base;
    const double y = (p.profile == Part::Profile::Cylinder ? p.length : p.width) / 2;
    TopTools_ListOfShape objects, tools;
    objects.Append(base);
    // Overshoot both faces to avoid coincident caps. All cuts form one feature.
    for (int i=0; i<p.holes; ++i) {
        const double x = p.length/2 + (i - (p.holes-1)/2.0) * p.pitch;
        tools.Append(cylinder(x, y, -1, p.diameter/2, p.thickness+2));
    }
    BRepAlgoAPI_Cut cut;
    cut.SetArguments(objects);
    cut.SetTools(tools);
    cut.Build();
    if (!cut.IsDone() || cut.HasErrors()) throw std::runtime_error("Through pocket failed");
    return cut.Shape();
}

Vec xyz(const gp_Pnt& p) {
    return {p.X(), p.Y(), p.Z()};
}

void meshForDisplay(const TopoDS_Shape& shape, Geometry& result) {
    BRepMesh_IncrementalMesh mesher(shape, deflectionMm, false, angleRad, false);
    if (!mesher.IsDone()) throw std::runtime_error("Could not mesh the solid");
    TopTools_MapOfShape seen;
    for (TopExp_Explorer it(shape,TopAbs_FACE); it.More(); it.Next()) {
        const auto& face = TopoDS::Face(it.Current());
        TopLoc_Location loc;
        const auto mesh = BRep_Tool::Triangulation(face, loc);
        if (mesh.IsNull() || mesh->NbTriangles()==0)
            throw std::runtime_error("A face has no triangulation");
        if (result.triangles.size()+mesh->NbTriangles() > maxTriangles)
            throw std::runtime_error("Model exceeds the preview limit of one million triangles");
        const auto node = [&](int i) {
            return mesh->Node(i).Transformed(loc.Transformation());
        };
        ++result.faces;
        for (int i = 1; i <= mesh->NbTriangles(); ++i) {
            int a,b,c;
            mesh->Triangle(i).Get(a,b,c);
            if ((face.Orientation()==TopAbs_REVERSED) != bool(loc.Transformation().IsNegative()))
                std::swap(b,c);
            const gp_Pnt pa=node(a), pb=node(b), pc=node(c);
            const gp_Vec n = gp_Vec(pa,pb).Crossed(gp_Vec(pa,pc));
            if (n.SquareMagnitude() == 0) continue; // pole on a curved surface
            const auto normal = n.Normalized();
            result.triangles.push_back({xyz(pa),xyz(pb),xyz(pc),
                {normal.X(),normal.Y(),normal.Z()},result.faces});
        }
        // Draw exact topological boundaries sampled on the same display mesh.
        // Skip shared edges already emitted and periodic surface seams.
        for (TopExp_Explorer e(face,TopAbs_EDGE); e.More(); e.Next()) {
            const auto& edge=TopoDS::Edge(e.Current());
            if (BRep_Tool::Degenerated(edge) || BRep_Tool::IsClosed(edge,face)) continue;
            const auto polygon = BRep_Tool::PolygonOnTriangulation(edge,mesh,loc);
            if (polygon.IsNull() || polygon->NbNodes() < 2 || !seen.Add(edge)) continue;
            auto& line = result.edges.emplace_back();
            line.reserve(polygon->NbNodes());
            for (int i=1; i<=polygon->NbNodes(); ++i)
                line.push_back(xyz(node(polygon->Node(i))));
        }
    }
    if (result.triangles.empty()) throw std::runtime_error("Model has no displayable faces");
}

Geometry measure(const TopoDS_Shape& shape) {
    if (shape.IsNull()) throw std::runtime_error("Empty geometry");
    Geometry g;
    for (TopExp_Explorer it(shape, TopAbs_SOLID); it.More(); it.Next()) ++g.solids;
    if (!g.solids || TopExp_Explorer(shape, TopAbs_FACE, TopAbs_SOLID).More())
        throw std::runtime_error("Expected closed solids without loose surfaces");
    for (TopExp_Explorer it(shape,TopAbs_SHELL); it.More(); it.Next()) {
        if (!BRep_Tool::IsClosed(it.Current())) throw std::runtime_error("Open shell");
    }
    if (!BRepCheck_Analyzer(shape).IsValid()) throw std::runtime_error("Invalid B-rep");

    // Compute mass properties and bounds from geometry before making any mesh.
    GProp_GProps volume, surface;
    BRepGProp::VolumeProperties(shape,volume,1e-8,true);
    BRepGProp::SurfaceProperties(shape,surface,1e-8);
    g.volume = volume.Mass();
    g.area = surface.Mass();
    if (!std::isfinite(g.volume) || g.volume<=0 || !std::isfinite(g.area) || g.area<=0)
        throw std::runtime_error("Invalid mass properties");
    Bnd_Box bounds;
    BRepBndLib::AddOptimal(shape,bounds,false,false);
    if (bounds.IsVoid() || bounds.IsOpen()) throw std::runtime_error("Unbounded geometry");
    bounds.Get(g.low.x,g.low.y,g.low.z,g.high.x,g.high.y,g.high.z);
    meshForDisplay(shape,g);
    g.solid = std::make_shared<Solid>(Solid{shape});
    g.valid = true;
    return g;
}

// Stage next to the destination. A failed transfer never truncates an existing file.
template<class F>
void exportFile(const fs::path& path, F write) {
    if (path.filename().empty()) throw std::runtime_error("Choose an output file");
    auto stage = path.parent_path() / (".zirex-export-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(stage)) throw std::runtime_error("Cannot stage export");
    const auto temp = stage / "part";
    std::error_code ec;
    try {
        std::ofstream out(temp, std::ios::binary);
        if (!out) throw std::runtime_error("Cannot open output file");
        write(out);
        out.close();
        if (!out) throw std::runtime_error("Failed to finish writing file");
        fs::rename(temp,path);
    } catch (...) {
        fs::remove(temp,ec);
        fs::remove(stage,ec);
        throw;
    }
    fs::remove(stage,ec);
}

void littleEndian(std::ostream& out, std::uint32_t bits) {
    for (unsigned i=0; i<32; i+=8) out.put(static_cast<char>(bits >> i));
}
} // namespace

Geometry measureShape(const TopoDS_Shape& s) { return withKernel([&]{return measure(s);}); }

Geometry build(const Part& p) {
    validatePart(p);
    return withKernel([&]{
        auto result = measure(cutPattern(pad(p), p));
        if (result.solids != 1) throw std::runtime_error("Part must be a single solid");
        return result;
    });
}

Geometry readStep(const fs::path& path) {
    std::scoped_lock lock(translatorMutex);
    return withKernel([&]{
        if (!fs::is_regular_file(path) || fs::file_size(path) > 64*1024*1024)
            throw std::runtime_error("Choose a STEP file up to 64 MiB");
        std::ifstream in(path, std::ios::binary);
        STEPControl_Reader reader;
        if (!in || reader.ReadStream("part.step",in) != IFSelect_RetDone)
            throw std::runtime_error("Cannot parse STEP file");
        reader.SetSystemLengthUnit(1.0); // target length unit is millimetres
        const int roots = reader.NbRootsForTransfer();
        if (roots < 1 || reader.TransferRoots() != roots)
            throw std::runtime_error("Incomplete STEP transfer");
        return measure(reader.OneShape());
    });
}

void writeStep(const Geometry& g, const fs::path& path) {
    if (!g.valid || !g.solid) throw std::runtime_error("No solid to export");
    std::scoped_lock lock(translatorMutex);
    withKernel([&]{
        STEPControl_Writer writer;
        if (writer.Transfer(g.solid->shape,STEPControl_AsIs)!=IFSelect_RetDone)
            throw std::runtime_error("Cannot translate solid to STEP");
        exportFile(path,[&](std::ostream& out){
            if (writer.WriteStream(out)!=IFSelect_RetDone)
                throw std::runtime_error("Cannot write STEP data");
        });
    });
}

void writeStl(const Geometry& g, const fs::path& path) {
    if (!g.valid || !g.solid || g.triangles.empty() || g.triangles.size()>maxTriangles)
        throw std::runtime_error("No valid mesh to export");
    exportFile(path,[&](std::ostream& out) {
        char header[80] = "Zerix | units=mm | chord=0.05 mm | angle=0.15 rad";
        out.write(header, sizeof header);
        littleEndian(out,static_cast<std::uint32_t>(g.triangles.size()));
        for (const auto& t : g.triangles) {
            for (const Vec& p : {t.normal,t.a,t.b,t.c}) {
                for (double value : {p.x,p.y,p.z}) {
                    littleEndian(out,std::bit_cast<std::uint32_t>(static_cast<float>(value)));
                }
            }
            out.put(0).put(0);
        }
    });
}

} // namespace zx
