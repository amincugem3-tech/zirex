#include "adapters/Drawing.h"
#include "core/ValidatePart.h"

#include <QSaveFile>
#include <QString>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string>

namespace zx {
namespace {
using std::string;

// Locale-independent shortest decimals. Avoid scientific notation in old plotters.
string number(double v) {
    char text[64];
    auto end = std::to_chars(text, text + sizeof text, v, std::chars_format::fixed);
    if (end.ec != std::errc{}) throw std::runtime_error("Drawing coordinate is out of range.");
    return {text, end.ptr};
}

struct Profile {
    const Part& part;
    const bool round = part.profile == Part::Profile::Cylinder;
    const double w = part.length, h = round ? w : part.width;
    double x(int index) const { return w / 2 + (index - (part.holes - 1) / 2.0) * part.pitch; }
};

string dxf(const Profile& shape) {
    const auto& p = shape.part;
    const double w = shape.w, h = shape.h, r = p.fillet;
    string file;
    int handle = 100;
    auto tag = [&](int id, const string& value) {
        file += std::to_string(id) + "\r\n" + value + "\r\n";
    };
    auto point = [&](int index, double x, double y) {
        tag(10 + index, number(x)); tag(20 + index, number(y)); tag(30 + index, "0");
    };
    // ASCII DXF 2000, group 70=4 is millimetres for $INSUNITS.
    tag(0, "SECTION"); tag(2, "HEADER");
    tag(9, "$ACADVER"); tag(1, "AC1015");
    tag(9, "$INSUNITS"); tag(70, "4");
    tag(9, "$MEASUREMENT"); tag(70, "1");
    tag(9, "$EXTMIN"); point(0, 0, 0);
    tag(9, "$EXTMAX"); point(0, w, h);
    tag(0, "ENDSEC");
    tag(0, "SECTION"); tag(2, "TABLES");
    tag(0, "TABLE"); tag(2, "LAYER"); tag(5, "10"); tag(330, "0");
    tag(100, "AcDbSymbolTable"); tag(70, "3");
    for (const string layer : {"0", "OUTLINE", "BORES"}) {
        tag(0, "LAYER"); tag(5, std::to_string(handle++)); tag(330, "10");
        tag(100, "AcDbSymbolTableRecord"); tag(100, "AcDbLayerTableRecord");
        tag(2, layer); tag(70, "0"); tag(62, "7"); tag(6, "CONTINUOUS");
    }
    tag(0, "ENDTAB"); tag(0, "ENDSEC");
    tag(0, "SECTION"); tag(2, "ENTITIES");
    auto entity = [&](const string& type, const string& layer) {
        tag(0, type); tag(5, std::to_string(handle++)); tag(100, "AcDbEntity"); tag(8, layer);
    };
    auto line = [&](double x1, double y1, double x2, double y2) {
        entity("LINE", "OUTLINE"); tag(100, "AcDbLine");
        point(0, x1, y1); point(1, x2, y2);
    };
    auto circle = [&](const string& layer, double x, double radius) {
        entity("CIRCLE", layer); tag(100, "AcDbCircle");
        point(0, x, h/2); tag(40, number(radius));
    };
    auto arc = [&](double x, double y, int angle) {
        if (r == 0) return;
        entity("ARC", "OUTLINE"); tag(100, "AcDbCircle");
        point(0, x, y); tag(40, number(r)); tag(100, "AcDbArc");
        tag(50, number(angle)); tag(51, number(angle + 90));
    };
    if (shape.round) {
        circle("OUTLINE", w/2, w/2);
    } else {
        line(r, 0, w-r, 0); arc(w-r, r, 270);
        line(w, r, w, h-r); arc(w-r, h-r, 0);
        line(w-r, h, r, h); arc(r, h-r, 90);
        line(0, h-r, 0, r); arc(r, r, 180);
    }
    for (int i = 0; i < p.holes; ++i) circle("BORES", shape.x(i), p.diameter/2);
    tag(0, "ENDSEC"); tag(0, "EOF");
    return file;
}

struct Svg {
    string xml;
    Svg(double w, double h) {
        xml = "<svg xmlns='http://www.w3.org/2000/svg' width='" + number(w)
            + "mm' height='" + number(h) + "mm' viewBox='0 0 " + number(w) + " "
            + number(h) + "' overflow='visible' fill='none'>\n";
    }
    void line(double x1, double y1, double x2, double y2, const string& style) {
        xml += "<path class='" + style + "' d='M" + number(x1) + " " + number(y1)
             + "L" + number(x2) + " " + number(y2) + "'/>\n";
    }
    void rect(double x, double y, double w, double h, const string& style, double r=0) {
        xml += "<rect class='" + style + "' x='" + number(x) + "' y='" + number(y)
            + "' width='" + number(w) + "' height='" + number(h) + "' rx='" + number(r) + "'/>\n";
    }
    void circle(double x, double y, double r) {
        xml += "<circle class='profile' cx='" + number(x) + "' cy='" + number(y)
            + "' r='" + number(r) + "'/>\n";
    }
    void label(double x, double y, const string& content, const string& style="note",
               const string& anchor="start", bool vertical=false) {
        // Only constants and formatted numbers enter the sheet.
        xml += "<text class='" + style + "' text-anchor='" + anchor + "' transform='translate("
            + number(x) + " " + number(y) + ")" + (vertical ? " rotate(-90)" : "")
            + "'>" + content + "</text>\n";
    }
    void dimension(double x, double y, double extent, const string& value, bool vertical) {
        xml += "<g transform='translate(" + number(x) + " " + number(y) + ")"
            + (vertical ? " rotate(-90)" : "") + "'>\n";
        line(-2, 0, extent+2, 0, "dim");
        for (double offset : {0., extent}) {
            line(offset-1.1, 1.1, offset+1.1, -1.1, "tick");
            line(offset, -2, offset, 7, "dim");
        }
        label(extent/2, -2, value, "value", "middle");
        xml += "</g>\n";
    }
    void top(const Profile& shape, double x, double y, double k) {
        if (shape.round) circle(x+shape.w*k/2, y+shape.h*k/2, shape.w*k/2);
        else rect(x, y, shape.w*k, shape.h*k, "profile", shape.part.fillet*k);
        for (int i=0; i<shape.part.holes; ++i)
            circle(x+shape.x(i)*k, y+shape.h*k/2, shape.part.diameter*k/2);
    }
};

string profileSvg(const Profile& shape) {
    Svg svg(shape.w, shape.h);
    const double pen = std::min({0.1, shape.w/50, shape.h/50});
    svg.xml += "<g stroke='black' stroke-width='" + number(pen) + "'>\n";
    svg.top(shape, 0, 0, 1);
    return svg.xml + "</g>\n</svg>\n";
}

string sheetSvg(const Profile& shape) {
    const auto& p = shape.part;
    const double fit = std::min(144/shape.w, 98/(shape.h+p.thickness));
    // 1, 2 or 5 times a power of ten, rounded down to stay on the sheet.
    const double base = std::pow(10., std::floor(std::log10(fit)));
    const double k = (fit>=5*base ? 5 : fit>=2*base ? 2 : 1)*base;
    const double w = k*shape.w, h = k*shape.h, t = k*p.thickness;
    const double x = 112-w/2, y = 47+(98-h-t)/2, front = y+h+21;
    auto fmt = [](double value){
        return QString::number(value,'g',10).toStdString();
    };
    const string scale = k>=1 ? fmt(k)+":1" : "1:"+fmt(1/k);
    Svg s(297,210);
    s.xml += R"svg(<style>
text { font-family: 'Segoe UI', sans-serif; font-size: 3.2px; fill: #183143 }
.profile { stroke: #152f41; stroke-width: 0.52 }
.frame { stroke: #244459; stroke-width: 0.32 }
.dim { stroke: #597485; stroke-width: 0.18 }
.tick { stroke: #254760; stroke-width: 0.42 }
.center { stroke: #157992; stroke-width: 0.16; stroke-dasharray: 6 1.2 1 1.2 }
.hidden { stroke: #3a5261; stroke-width: 0.21; stroke-dasharray: 2 1 }
.title { font-size: 4.5px; font-weight: bold }
.brand { font-size: 6px; font-weight: bold; letter-spacing: 0.45px }
.small { font-size: 2.65px; fill: #486474; letter-spacing: 0.18px }
.value { font-size: 3.6px; font-weight: bold }
</style>
)svg";
    s.rect(10,9,277,192,"frame");
    s.line(10,25,287,25,"frame"); s.line(10,174,287,174,"frame");
    s.line(209,25,209,201,"frame");
    s.label(16,19.5,"ZERIX","brand");
    s.label(51,19,"PART DESIGN   /   ORTHOGRAPHIC VIEWS","small");
    s.label(281,19,"A4    /    01","value","end");
    s.top(shape,x,y,k);
    s.rect(x,front,w,t,"profile");
    s.label(15,y+h/2+1,"TOP","small");
    s.label(15,front+t/2+1,"FRONT","small");
    s.dimension(x,y-8,w,(shape.round ? "&#216; " : "")+fmt(shape.w),false);
    if (!shape.round) s.dimension(x-8,y+h,h,fmt(shape.h),true);
    s.dimension(x-8,front+t,t,fmt(p.thickness),true);
    if (shape.round || p.holes) s.line(x-4,y+h/2,x+w+4,y+h/2,"center");
    if (shape.round) {
        s.line(112,y-4,112,y+h+4,"center");
        s.line(112,front-3,112,front+t+3,"center");
    }
    if (p.fillet) {
        for (double u : {x+p.fillet*k,x+w-p.fillet*k}) s.line(u,front,u,front+t,"dim");
    }
    for (int i=0; i<p.holes; ++i) {
        const double u=x+shape.x(i)*k, radius=p.diameter*k/2;
        if (!shape.round) {
            s.line(u,y+h/2-radius-2,u,y+h/2+radius+2,"center");
            s.line(u,front-3,u,front+t+3,"center");
        }
        for (double a : {u-radius,u+radius}) s.line(a,front,a,front+t,"hidden");
    }
    s.label(215,36,"FEATURES","title");
    auto row = [&](double pos, const string& key, const string& value) {
        s.line(215,pos-6,281,pos-6,"dim");
        s.label(215,pos,key,"small");
        s.label(281,pos,value,"note","end");
    };
    row(47,shape.round ? "DIAMETER" : "LENGTH", fmt(shape.w));
    if (!shape.round) row(57,"WIDTH",fmt(shape.h));
    row(67,"THICKNESS",fmt(p.thickness));
    if (p.fillet) row(77,"4 CORNERS","R "+fmt(p.fillet));
    if (p.holes) {
        s.label(215,93,"THROUGH BORES","title");
        row(104,"COUNT",std::to_string(p.holes));
        row(114,"DIAMETER",fmt(p.diameter));
        row(124,"FIRST X",fmt(shape.x(0)));
        row(134,"CENTRE Y",fmt(shape.h/2));
        if (p.holes>1) row(144,"PITCH X",fmt(p.pitch));
        s.label(215,155,"Origin at lower left of top-view box.");
        s.label(215,161,"Centres measured right and up.");
    }
    s.label(16,182,"DESCRIPTION","small");
    s.label(16,194,shape.round ? "CYLINDER" : "RECTANGULAR PLATE","title");
    s.line(101,174,101,201,"frame");
    s.label(107,182,"DRAWING STATUS","small");
    s.label(107,192,"For design review. Dimensions in millimetres.");
    s.label(107,197,"Verify tolerances before manufacture.");
    s.label(215,182,"SCALE","small");
    s.label(215,194,scale,"title");
    s.label(249,182,"PROJECTION","small");
    s.label(249,194,"Third angle");
    return s.xml + "</svg>\n";
}
} // namespace

void writeDrawing(const Part& p, const std::filesystem::path& path, bool dimensioned) {
    validatePart(p);
    const Profile shape{p};
    const auto extension = QString::fromStdU16String(path.extension().u16string()).toLower();
    string content;
    if (extension == ".svg") content = dimensioned ? sheetSvg(shape) : profileSvg(shape);
    else if (extension == ".dxf" && !dimensioned) content = dxf(shape);
    else throw std::runtime_error("Use DXF or SVG for profiles and SVG for dimensioned sheets.");
    QSaveFile file(QString::fromStdU16String(path.u16string()));
    if (!file.open(QIODevice::WriteOnly)
        || file.write(content.data(), qint64(content.size())) != qint64(content.size())
        || !file.commit()) {
        throw std::runtime_error("Could not save drawing: " + file.errorString().toStdString());
    }
}
} // namespace zx
