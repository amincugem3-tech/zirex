#include "adapters/OpenScad.h"
#include "core/ValidatePart.h"

#include <QSaveFile>
#include <QString>

#include <charconv>
#include <stdexcept>
#include <string>

namespace zx {
namespace {
std::string decimal(double value) {
    char text[64];
    const auto result = std::to_chars(text, text + sizeof text, value, std::chars_format::fixed);
    if (result.ec != std::errc{}) throw std::runtime_error("Invalid OpenSCAD dimension.");
    return {text, result.ptr};
}

std::string script(const Part& p) {
    std::string source = R"(// Zirex | Standalone parametric part in millimetres
// Edit with the OpenSCAD Customizer or override parameters with -D.

/* [Body] */
profile = )";
    source += p.profile == Part::Profile::Plate ? "\"plate\"" : "\"cylinder\"";
    source += "; // [plate,cylinder]\n";
    source += "// Length along X or outside diameter of the cylinder\n";
    source += "length = " + decimal(p.length) + ";\n";
    source += "// Width of the plate along Y\n";
    source += "width = " + decimal(p.width) + ";\n";
    source += "thickness = " + decimal(p.thickness) + ";\n";
    source += "// Radius at each plate corner. Use zero for square corners or a cylinder.\n";
    source += "fillet = " + decimal(p.fillet) + ";\n";
    source += "\n/* [Through holes] */\n";
    source += "holes = " + std::to_string(p.holes) + "; // [0:1:64]\n";
    source += "diameter = " + decimal(p.diameter) + ";\n";
    source += "// Centre-to-centre distance along X\n";
    source += "pitch = " + decimal(p.pitch) + ";\n";
    source += R"(
/* [Mesh] */
// Segments per circle. Multiples of four preserve the extreme X and Y coordinates.
segments = 256; // [64,128,256,512,1024]

/* [Hidden] */
is_round = profile == "cylinder";
span_y = is_round ? length : width;
gap = 0.0001;
$fn = segments;

function in_range(v) = is_num(v) && v >= 0.1 && v <= 10000;
assert(is_round || profile == "plate", "Choose plate or cylinder.");
assert(in_range(length) && in_range(width) && in_range(thickness), "Invalid body dimensions.");
assert(in_range(diameter) && in_range(pitch), "Invalid hole dimensions.");
assert(holes == floor(holes) && holes >= 0 && holes <= 64, "Use an integer hole count from 0 to 64.");
assert(!is_round || (holes <= 1 && fillet == 0), "A cylinder permits one central bore and no fillet.");
assert(fillet == 0 || (fillet >= 0.01 && 2*fillet + gap < min(length, width)), "Invalid corner radius.");
assert(holes < 2 || pitch > diameter + gap, "The bores would touch.");
assert(holes == 0 || ((holes-1)*pitch + diameter + 2*gap < length &&
                       diameter + 2*gap < span_y), "Bore reaches the outer wall.");
assert(segments >= 16 && segments <= 2048 && segments % 4 == 0, "Invalid circle resolution.");

module outline() {
    if (is_round)
        translate([length/2, length/2]) circle(d=length);
    else if (fillet == 0)
        square([length, width]);
    else
        hull()
            for (x = [fillet, length-fillet], y = [fillet, width-fillet])
                translate([x, y]) circle(r=fillet);
}

module pattern() {
    if (holes > 0)
        for (i = [0:holes-1])
            translate([length/2 + (i - (holes-1)/2)*pitch, span_y/2])
                circle(d=diameter);
}

// The lower corner of the bounding box is at the origin.
linear_extrude(height=thickness, convexity=2*holes + 2)
    difference() {
        outline();
        pattern();
    }
)";
    return source;
}
} // namespace

void writeScad(const Part& p, const std::filesystem::path& path) {
    validatePart(p);
    const auto data = script(p);
    QSaveFile file(QString::fromStdU16String(path.u16string()));
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(data.data(), qint64(data.size())) != qint64(data.size()) ||
        !file.commit())
        throw std::runtime_error("Could not save OpenSCAD model: " + file.errorString().toStdString());
}
} // namespace zx
