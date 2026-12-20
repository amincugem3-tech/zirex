#include "ProfileDxf.h"
#include <clipper2/clipper.offset.h>
#include <QFileInfo>
#include <QSaveFile>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace zx {
namespace {
using namespace Clipper2Lib;
constexpr double unitsPerMm = 1'000'000.0;

// Test the actual integer geometry sent to Clipper. Rounding can collapse a
// narrow gap even if the original double-precision profile was simple.
void validateLoop(const Path64& path) {
    const auto n = path.size();
    if (n < 3 || Area(path) == 0)
        throw std::runtime_error("The profile collapsed. Reduce the offset or enlarge the sketch.");
    for (size_t i = 0; i < n; ++i) {
        const auto& a = path[i];
        const auto& b = path[(i + 1) % n];
        if (a == b) throw std::runtime_error("A profile edge has zero length.");
        for (size_t j = 0; j < n; ++j) {
            if (j == i || j == (i + 1) % n) continue;
            const auto& c = path[j];
            const auto& d = path[(j + 1) % n];
            const int side = CrossProductSign(a, b, c);
            if ((!side && c.x >= std::min(a.x, b.x) && c.x <= std::max(a.x, b.x)
                       && c.y >= std::min(a.y, b.y) && c.y <= std::max(a.y, b.y)) ||
                (j > i && side * CrossProductSign(a, b, d) < 0 &&
                 CrossProductSign(c, d, a) * CrossProductSign(c, d, b) < 0))
                throw std::runtime_error("The profile touches or crosses itself at DXF precision.");
        }
    }
}

Paths64 contours(const std::vector<Vec>& points, double offsetMm) {
    if (points.size() < 3 || points.size() > 256)
        throw std::runtime_error("A profile requires 3 to 256 points.");
    if (!std::isfinite(offsetMm) || std::abs(offsetMm) > 1000)
        throw std::runtime_error("Offset must be between -1000 and 1000 mm.");
    const auto delta = std::llround(offsetMm * unitsPerMm);
    if (offsetMm != 0 && !delta)
        throw std::runtime_error("Offset is below DXF precision.");
    Path64 path;
    for (const auto& p : points) {
        if (!(std::abs(p.x) <= 10000 && std::abs(p.y) <= 10000 && p.z == 0))
            throw std::runtime_error("Profile points must lie within +/-10000 mm on XY.");
        path.emplace_back(std::llround(p.x * unitsPerMm), std::llround(p.y * unitsPerMm));
    }
    validateLoop(path);
    if (Area(path) < 0) std::reverse(path.begin(), path.end());
    if (!delta) return {path};

    ClipperOffset offset(2.0);
    offset.AddPath(path, JoinType::Miter, EndType::Polygon);
    Paths64 paths;
    offset.Execute(static_cast<double>(delta), paths);
    if (offset.ErrorCode() || paths.empty())
        throw std::runtime_error("Offset leaves no usable contour. Try a smaller distance.");
    for (const auto& loop : paths) validateLoop(loop);
    return paths;
}

QByteArray drawing(const Paths64& paths) {
    QByteArray data;
    auto tag = [&](int code, const QByteArray& value) {
        data += QByteArray::number(code) + "\r\n" + value + "\r\n";
    };
    auto xy = [&](int64_t x, int64_t y) {
        tag(10, QByteArray::number(x / unitsPerMm, 'f', 6));
        tag(20, QByteArray::number(y / unitsPerMm, 'f', 6));
    };
    int id = 32;
    auto handle = [&] { tag(5, QByteArray::number(id++, 16).toUpper()); };
    const auto bounds = GetBounds(paths);
    tag(0, "SECTION"); tag(2, "HEADER");
    tag(9, "$ACADVER"); tag(1, "AC1015");
    tag(9, "$INSUNITS"); tag(70, "4");
    tag(9, "$MEASUREMENT"); tag(70, "1");
    tag(9, "$EXTMIN"); xy(bounds.left, bounds.top); tag(30, "0");
    tag(9, "$EXTMAX"); xy(bounds.right, bounds.bottom); tag(30, "0");
    tag(0, "ENDSEC");
    tag(0, "SECTION"); tag(2, "TABLES");
    tag(0, "TABLE"); tag(2, "LAYER"); tag(5, "10"); tag(330, "0");
    tag(100, "AcDbSymbolTable"); tag(70, "3");
    for (auto layer : {"0", "OUTLINE", "INNER"}) {
        tag(0, "LAYER"); handle(); tag(330, "10");
        tag(100, "AcDbSymbolTableRecord"); tag(100, "AcDbLayerTableRecord");
        tag(2, layer); tag(70, "0"); tag(62, "7"); tag(6, "CONTINUOUS");
    }
    tag(0, "ENDTAB"); tag(0, "ENDSEC");
    tag(0, "SECTION"); tag(2, "ENTITIES");
    for (const auto& loop : paths) {
        tag(0, "LWPOLYLINE"); handle(); tag(100, "AcDbEntity");
        tag(8, Area(loop) > 0 ? "OUTLINE" : "INNER");
        tag(100, "AcDbPolyline");
        tag(90, QByteArray::number(static_cast<int>(loop.size())));
        tag(70, "1"); // Closed without a duplicate endpoint.
        for (const auto& p : loop) xy(p.x, p.y);
    }
    tag(0, "ENDSEC"); tag(0, "EOF");
    return data;
}
}

int exportProfileDxf(const std::vector<Vec>& points, double offsetMm, const QString& path) {
    if (QFileInfo(path).suffix().toLower() != "dxf")
        throw std::runtime_error("Choose a .dxf file for profile export.");
    const auto paths = contours(points, offsetMm);
    auto bytes = drawing(paths);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        throw std::runtime_error("Could not save DXF. Check the destination folder.");
    return int(paths.size());
}
}
