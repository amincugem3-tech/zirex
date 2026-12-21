#include "adapters/ThreeMF.h"
#include <QDataStream>
#include <QSaveFile>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <stdexcept>
#include <vector>

namespace zx {
namespace {
using Face = std::array<int,3>;
struct Mesh {
    std::vector<Vec> points;
    std::vector<Face> faces;
};

Vec minus(Vec a, Vec b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
Vec cross(Vec a, Vec b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}

// OCCT triangles from neighboring faces do not share indices. Snap to a
// 0.0000001 mm grid to merge seams while keeping the CAD solid untouched.
Mesh weld(const Geometry& g) {
    if (!g.valid || g.triangles.empty() || g.triangles.size()>1'000'000)
        throw std::runtime_error("3MF needs a valid solid with at most one million triangles.");
    Mesh mesh;
    std::map<std::array<qint64,3>, int> nodes;
    auto snap = [](double mm) {
        if (!std::isfinite(mm) || std::abs(mm)>1.e8)
            throw std::runtime_error("Coordinate outside the 3MF export range.");
        return std::llround(mm * 1.e7);
    };
    auto index = [&](Vec v) {
        const std::array<qint64,3> key{snap(v.x),snap(v.y),snap(v.z)};
        auto [it, fresh] = nodes.try_emplace(key, int(mesh.points.size()));
        if (fresh) mesh.points.push_back({key[0]/1.e7,key[1]/1.e7,key[2]/1.e7});
        return it->second;
    };
    mesh.faces.reserve(g.triangles.size());
    for (const auto& t : g.triangles)
        mesh.faces.push_back({index(t.a),index(t.b),index(t.c)});
    return mesh;
}

void validate(const Mesh& mesh) {
    // Every undirected edge must be shared exactly twice, in opposite directions.
    std::vector<std::array<int,3>> edges;
    edges.reserve(3 * mesh.faces.size());
    long double signedVolume6=0;
    for (const auto& face : mesh.faces) {
        auto a=mesh.points[face[0]], b=mesh.points[face[1]], c=mesh.points[face[2]];
        auto n=cross(minus(b,a),minus(c,a));
        if (n.x==0 && n.y==0 && n.z==0)
            throw std::runtime_error("Degenerate triangle in 3MF mesh.");
        auto r=minus(a,mesh.points.front());
        signedVolume6+=r.x*n.x + r.y*n.y + r.z*n.z;
        for (int i=0; i<3; ++i) {
            int u=face[i],v=face[(i+1)%3];
            edges.push_back({std::min(u,v),std::max(u,v),u<v ? 1 : -1});
        }
    }
    std::sort(edges.begin(),edges.end());
    for (size_t i=0; i<edges.size(); i+=2) {
        const auto [u,v,sign]=edges[i];
        if (i+1==edges.size() || sign!=-1 || edges[i+1]!=std::array<int,3>{u,v,1})
            throw std::runtime_error("3MF requires a closed, consistently wound manifold mesh.");
    }
    if (!(signedVolume6>0)) throw std::runtime_error("3MF mesh has nonpositive volume.");
}

QByteArray modelXml(const std::vector<SceneMesh>& parts) {
    QByteArray xml = R"(<?xml version="1.0" encoding="UTF-8"?>
<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">
<metadata name="Application">Zerix</metadata>
<resources>
)";
    if(parts.empty() || parts.size()>96)throw std::runtime_error("Choose 1 to 96 parts for 3MF.");
    QByteArray items;
    size_t triangles=0;
    for(size_t i=0;i<parts.size();++i){
        auto& part=parts[i];
        if(!part.shape || (triangles+=part.shape->triangles.size())>1'000'000)
            throw std::runtime_error("Invalid 3MF assembly or too many triangles.");
        // Weld within each solid component. Coincident edges of touching
        // components belong to separate meshes in a 3MF build.
        const auto mesh=weld(*part.shape);
        validate(mesh);
        auto id=QByteArray::number(int(i+1));
        xml += "<object id=\"" + id + "\" type=\"model\" name=\"" +
               part.name.toHtmlEscaped().toUtf8() + "\"><mesh><vertices>\n";
        for (auto v : mesh.points)
            xml += "<vertex x=\"" + QByteArray::number(v.x,'f',7) + "\" y=\"" +
                QByteArray::number(v.y,'f',7) + "\" z=\"" + QByteArray::number(v.z,'f',7) + "\"/>\n";
        xml += "</vertices><triangles>\n";
        for (auto t : mesh.faces)
            xml += "<triangle v1=\"" + QByteArray::number(t[0]) + "\" v2=\"" +
                QByteArray::number(t[1]) + "\" v3=\"" + QByteArray::number(t[2]) + "\"/>\n";
        xml += "</triangles></mesh></object>\n";
        items += "<item objectid=\"" + id + "\"/>\n";
    }
    xml += "</resources><build>" + items + "</build></model>\n";
    return xml;
}

quint32 crc32(const QByteArray& data) {
    static constexpr auto table=[] {
        std::array<quint32,256> entries{};
        for (quint32 i=0;i<256;++i) {
            auto value=i;
            for (int bit=0;bit<8;++bit) value=(value>>1) ^ ((value&1) ? 0xedb88320u : 0u);
            entries[i]=value;
        }
        return entries;
    }();
    quint32 crc=0xffffffffu;
    for (unsigned char c : data) crc=table[(crc^c)&255] ^ (crc>>8);
    return ~crc;
}

// Fixed three-entry OPC package. Use ZIP's stored method and a fixed
// 1980-01-01 timestamp. The mesh limit keeps every offset well below 4 GiB.
void writePackage(QSaveFile& file, const QByteArray& model) {
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    QByteArray directory;
    QDataStream central(&directory,QIODevice::WriteOnly);
    central.setByteOrder(QDataStream::LittleEndian);
    auto member=[&](const QByteArray& name,const QByteArray& data) {
        const auto offset=quint32(file.pos()),size=quint32(data.size()),crc=crc32(data);
        auto fields=[&](QDataStream& s) {
            s << quint16(20) << quint16(0) << quint16(0) << quint16(0) << quint16(33)
              << crc << size << size << quint16(name.size()) << quint16(0);
        };
        out << quint32(0x04034b50);
        fields(out);
        out.writeRawData(name.constData(),int(name.size()));
        out.writeRawData(data.constData(),int(data.size()));
        central << quint32(0x02014b50) << quint16(20);
        fields(central);
        central << quint16(0) << quint16(0) << quint16(0) << quint32(0) << offset;
        central.writeRawData(name.constData(),int(name.size()));
    };
    member("[Content_Types].xml",R"(<?xml version="1.0" encoding="UTF-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>
</Types>)");
    member("_rels/.rels",R"(<?xml version="1.0" encoding="UTF-8"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel" Target="/3D/3dmodel.model"/>
</Relationships>)");
    member("3D/3dmodel.model",model);
    const auto offset=quint32(file.pos());
    out.writeRawData(directory.constData(),int(directory.size()));
    out << quint32(0x06054b50) << quint16(0) << quint16(0) << quint16(3) << quint16(3)
        << quint32(directory.size()) << offset << quint16(0);
    if (central.status()!=QDataStream::Ok || out.status()!=QDataStream::Ok)
        throw std::runtime_error("Could not write 3MF archive.");
}
}

void write3mf(const Geometry& geometry, const std::filesystem::path& path) {
    writeScene3mf({{&geometry,"Zerix Part",0}},path);
}

void writeScene3mf(const std::vector<SceneMesh>& parts, const std::filesystem::path& path) {
    auto xml=modelXml(parts);
    QSaveFile file(QString::fromUtf8(path.u8string().c_str()));
    if (!file.open(QIODevice::WriteOnly)) throw std::runtime_error("Cannot open 3MF destination.");
    writePackage(file,xml);
    if (!file.commit()) throw std::runtime_error("Cannot save 3MF archive.");
}
} // namespace zx
