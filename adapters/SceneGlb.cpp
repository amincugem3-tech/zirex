#include "SceneGlb.h"
#include "Assembly.h"
#include "MeshOptimization.h"
#include "tiny_gltf_v3.h"
#include <QSaveFile>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <unordered_map>

namespace zx {
namespace {
double linearChannel(unsigned value) {
    const double s = (value & 255) / 255.0;
    return s <= .04045 ? s/12.92 : std::pow((s+.055)/1.055, 2.4);
}

using Point = std::array<double,3>;
struct Corner {
    int face;
    Point p;
    bool operator==(const Corner&) const = default;
};
struct Hash {
    size_t operator()(const Corner& v) const {
        size_t k = v.face;
        for (double c : v.p) k ^= std::hash<double>{}(c) + 0x9e3779b9 + (k<<6) + (k>>2);
        return k;
    }
};
struct Vertex {
    Point position, normal;
};
using Bytes = std::vector<uint8_t>;
void push(Bytes& output, const void* src, size_t count) {
    const auto* p = static_cast<const uint8_t*>(src);
    output.insert(output.end(), p, p+count);
}

struct PartData {
    QByteArray name;
    Point lo{}, hi{};
    tg3_str_int_pair layout[2]{};
    tg3_kv_pair tags[2]{};
    tg3_value metadata{};
};

void addMesh(const Geometry& g, Bytes& data, PartData& info, int index, tg3_node& node,
             tg3_buffer_view* views, tg3_accessor* attributes) {
    // Each component has a local origin so it can be rotated independently.
    const Point center{(g.low.x+g.high.x)*.0005, (g.low.z+g.high.z)*.0005, -(g.low.y+g.high.y)*.0005};
    for (int j=0; j<3; ++j) {
        if (!std::isfinite(center[j])) throw std::runtime_error("Invalid bounds for GLB.");
        node.translation[j] = center[j];
    }
    // Share vertices only inside one CAD face. This smooths curved faces while
    // retaining separate normals at the edges of a machined part.
    std::unordered_map<Corner,uint32_t,Hash> lookup;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    indices.reserve(g.triangles.size()*3);
    for (const auto& t : g.triangles) {
        Point normal{t.normal.x,t.normal.z,-t.normal.y};
        for (auto v : {t.a, t.b, t.c}) {
            Point pos{v.x*.001-center[0], v.z*.001-center[1], -v.y*.001-center[2]};
            for (double value : pos)
                if (!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max())
                    throw std::runtime_error("Invalid point for GLB.");
            const auto [it, fresh] = lookup.emplace(Corner{t.face,pos},uint32_t(vertices.size()));
            if (fresh) vertices.push_back(Vertex{pos, {}});
            auto& target = vertices[it->second];
            for (int j=0; j<3; ++j) target.normal[j]+=normal[j];
            indices.push_back(it->second);
        }
    }

    optimizeTriangleOrder(indices,vertices.size());
    views[0].byte_offset = data.size();
    views[0].byte_stride = 6*sizeof(float);
    views[0].target = TG3_TARGET_ARRAY_BUFFER;
    info.lo.fill(std::numeric_limits<double>::infinity());
    info.hi.fill(-std::numeric_limits<double>::infinity());
    for (const auto& v : vertices) {
        const double n = std::hypot(v.normal[0], v.normal[1], v.normal[2]);
        if (!std::isfinite(n) || n<1e-12) throw std::runtime_error("Invalid GLB vertex normal.");
        float row[6];
        for (int j=0; j<3; ++j) {
            row[j] = float(v.position[j]);
            row[j+3] = float(v.normal[j]/n);
            info.lo[j] = std::min(info.lo[j],double(row[j]));
            info.hi[j] = std::max(info.hi[j],double(row[j]));
        }
        push(data, row, sizeof row);
    }
    views[0].byte_length = data.size()-views[0].byte_offset;
    views[1].byte_offset = data.size();
    views[1].target = TG3_TARGET_ELEMENT_ARRAY_BUFFER;
    views[1].byte_length = indices.size()*sizeof(uint32_t);
    push(data, indices.data(), views[1].byte_length);
    for (int j=0; j<2; ++j) {
        attributes[j].buffer_view = 2*index;
        attributes[j].type = TG3_TYPE_VEC3;
        attributes[j].component_type = TG3_COMPONENT_TYPE_FLOAT;
        attributes[j].count = vertices.size();
    }
    attributes[1].byte_offset = 3*sizeof(float);
    attributes[0].min_values = info.lo.data();
    attributes[0].max_values = info.hi.data();
    attributes[0].min_values_count = attributes[0].max_values_count = 3;
    attributes[2].buffer_view = 2*index+1;
    attributes[2].component_type = TG3_COMPONENT_TYPE_UNSIGNED_INT;
    attributes[2].type = TG3_TYPE_SCALAR;
    attributes[2].count = indices.size();
}

struct MotionClip {
    Point pivot;
    std::vector<int32_t> children;
    std::vector<float> times,values;
    bool hinge;
    // TinyGLTF stores non-owning pointers. These must outlive serialization.
    double start=0,stop=0;
    tg3_animation track{};
    tg3_animation_channel channel{};
    tg3_animation_sampler sampler{};

    void attach(std::vector<tg3_node>& nodes,std::vector<int32_t>& roots,
                std::vector<tg3_accessor>& accessors,std::vector<tg3_buffer_view>& views,
                Bytes& data) {
        const int parent=int(nodes.size());
        for (auto index:children) {
            roots[index]=-1;
            for (int j=0;j<3;++j) nodes[index].translation[j]-=pivot[j];
        }
        std::erase(roots,-1);
        roots.push_back(parent);
        auto& node=nodes.emplace_back();
        node.name=hinge ? tg3_str{"Zerix hinge",11} : tg3_str{"Zerix slider",12};
        node.camera=node.skin=node.light=node.emitter=node.mesh=-1;
        node.rotation[3]=1;
        std::fill_n(node.scale,3,1.);
        std::copy(pivot.begin(),pivot.end(),node.translation);
        node.children=children.data();
        node.children_count=uint32_t(children.size());

        auto append=[&](const std::vector<float>& samples,int type) {
            auto& field=accessors.emplace_back();
            field.buffer_view=int(views.size());
            field.component_type=TG3_COMPONENT_TYPE_FLOAT;
            field.count=times.size();
            field.type=type;
            auto& view=views.emplace_back();
            view.byte_offset=data.size();
            view.byte_length=samples.size()*sizeof(float);
            push(data,samples.data(),view.byte_length);
            return int(accessors.size())-1;
        };
        sampler.input=append(times,TG3_TYPE_SCALAR);
        sampler.output=append(values,hinge ? TG3_TYPE_VEC4 : TG3_TYPE_VEC3);
        sampler.interpolation={"LINEAR",6};
        stop=times.back();
        auto& input=accessors[sampler.input];
        input.min_values=&start;
        input.max_values=&stop;
        input.min_values_count=input.max_values_count=1;

        channel.target.node=parent;
        channel.target.path=hinge ? tg3_str{"rotation",8} : tg3_str{"translation",11};
        track.name=node.name;
        track.channels=&channel;
        track.samplers=&sampler;
        track.channels_count=track.samplers_count=1;
    }
};

void writeScene(const std::vector<SceneMesh>& parts,const std::filesystem::path& path,MotionClip* clip) {
    static_assert(std::endian::native==std::endian::little && sizeof(float)==4);
    if (parts.empty() || parts.size()>1024) throw std::runtime_error("Choose 1 to 1024 assembly components.");
    const int count = int(parts.size());
    std::vector<tg3_node> nodes(count);
    std::vector<tg3_mesh> meshes(count);
    std::vector<tg3_material> materials(count);
    std::vector<tg3_primitive> primitives(count);
    std::vector<tg3_accessor> accessors(3*count);
    std::vector<tg3_buffer_view> views(2*count);
    std::vector<PartData> details(count);
    std::vector<int32_t> roots(count);
    Bytes data;
    size_t total = 0;
    for (int i=0; i<count; ++i) {
        const auto& part = parts[i];
        if (!part.shape || !part.shape->valid || part.shape->triangles.empty() ||
                part.shape->triangles.size()>2'000'000-total)
            throw std::runtime_error("GLB needs valid components and at most two million triangles.");
        total += part.shape->triangles.size();
        roots[i] = i;
        auto& info = details[i];
        info.name = part.name.toUtf8();
        if (info.name.isEmpty()) info.name = "Component " + QByteArray::number(i+1);
        if (info.name.size()>4096 || info.name.contains('\0'))
            throw std::runtime_error("Invalid component name.");
        const tg3_str name{info.name.constData(),uint32_t(info.name.size())};
        auto& node = nodes[i];
        node.name = name;
        // Blender must disambiguate duplicate display names and may shorten
        // long ones, so also transfer their exact source labels as properties.
        info.tags[0].key = {"zirex_name",10};
        info.tags[0].value.type = TG3_VALUE_STRING;
        info.tags[0].value.string_val = name;
        info.tags[1].key = {"zirex_index",11};
        info.tags[1].value.type = TG3_VALUE_INT;
        info.tags[1].value.int_val = i;
        info.metadata.type = TG3_VALUE_OBJECT;
        info.metadata.object_data = info.tags;
        info.metadata.object_count = 2;
        node.ext.extras = &info.metadata;
        node.camera = node.skin = node.light = node.emitter = -1;
        node.mesh = i;
        node.rotation[3] = 1;
        std::fill_n(node.scale,3,1.);
        addMesh(*part.shape,data,info,i,node,&views[2*i],&accessors[3*i]);

        auto& mat = materials[i];
        mat.name = name;
        mat.alpha_mode = {"OPAQUE",6};
        mat.alpha_cutoff = .5;
        mat.normal_texture.index = mat.occlusion_texture.index = mat.emissive_texture.index = -1;
        auto& pbr = mat.pbr_metallic_roughness;
        pbr.base_color_texture.index = pbr.metallic_roughness_texture.index = -1;
        for (int k=0; k<3; ++k) pbr.base_color_factor[k] = linearChannel(part.rgb >> (16-8*k));
        pbr.base_color_factor[3] = 1;
        pbr.metallic_factor = .56;
        pbr.roughness_factor = .31;
        info.layout[0] = {{"POSITION",8},3*i};
        info.layout[1] = {{"NORMAL",6},3*i+1};
        auto& primitive = primitives[i];
        primitive.attributes = info.layout;
        primitive.attributes_count = 2;
        primitive.material = i;
        primitive.indices = 3*i+2;
        primitive.mode = TG3_MODE_TRIANGLES;
        meshes[i].name = name;
        meshes[i].primitives = &primitive;
        meshes[i].primitives_count = 1;
    }
    if (clip) clip->attach(nodes,roots,accessors,views,data);
    tg3_buffer buffer{};
    buffer.byte_length = data.size();
    buffer.data = {data.data(),data.size()};
    tg3_scene scene{};
    scene.name = {"Zerix Assembly",14};
    scene.nodes = roots.data();
    scene.nodes_count = uint32_t(roots.size());
    tg3_model model{};
    model.asset.generator = {"Zerix",5};
    model.asset.version = {"2.0",3};
    model.buffers = &buffer;
    model.buffers_count = 1;
    model.buffer_views = views.data();
    model.buffer_views_count = uint32_t(views.size());
    model.accessors = accessors.data();
    model.accessors_count = uint32_t(accessors.size());
    model.materials = materials.data();
    model.meshes = meshes.data();
    model.nodes = nodes.data();
    model.scenes = &scene;
    model.meshes_count = model.materials_count = count;
    model.nodes_count = uint32_t(nodes.size());
    if (clip) {
        model.animations=&clip->track;
        model.animations_count=1;
    }
    model.scenes_count = 1;
    if (tg3_validate(&model,TG3_STRICT,nullptr)!=TG3_OK)
        throw std::runtime_error("TinyGLTF rejected the assembly.");
    tg3_write_options options{};
    tg3_write_options_init(&options);
    options.write_binary = 1;
    options.embed_buffers = 0;
    uint8_t* bytes = nullptr;
    uint64_t size = 0;
    if (tg3_write_to_memory(&model,nullptr,&bytes,&size,&options)!=TG3_OK)
        throw std::runtime_error("Could not encode GLB assembly.");
    const auto freeBytes = [&options](uint8_t* p){ tg3_write_free(p,&options); };
    std::unique_ptr<uint8_t,decltype(freeBytes)> result(bytes,freeBytes);
    QSaveFile file(QString::fromUtf8(path.u8string().c_str()));
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(reinterpret_cast<const char*>(bytes),qint64(size))!=qint64(size) || !file.commit())
        throw std::runtime_error("Failed to save GLB assembly.");
}
} // namespace

void writeSceneGlb(const std::vector<SceneMesh>& parts,const std::filesystem::path& path) {
    writeScene(parts,path,nullptr);
}

void writeMotionGlb(const Assembly& a,const Build& b,int joint,double seconds,bool pingPong,
                    const std::filesystem::path& path) {
    const auto count=a.parts.size();
    if (count>1024 || joint<0 || size_t(joint)>=count || b.world.size()!=count ||
        b.local.size()!=count || b.poses.size()!=count)
        throw std::runtime_error("Select a joint in a rebuilt assembly.");
    const auto& c=a.parts[joint];
    if ((c.mate!=4 && c.mate!=5) || c.parent<0 || c.parent>=joint || !b.local[c.parent])
        throw std::runtime_error("Motion export requires a hinge or slider.");
    if (!(seconds>=.1 && seconds<=120))
        throw std::runtime_error("Choose a clip duration of 0.1 to 120 seconds.");
    if (!(c.lower>=-1.e6 && c.lower<c.upper && c.upper<=1.e6 &&
          c.lower<=c.travel && c.travel<=c.upper))
        throw std::runtime_error("Choose a valid joint position and increasing limits.");
    const int column=QStringList{"X","Y","Z"}.indexOf(c.axis);
    if (column<0) throw std::runtime_error("Invalid joint axis.");

    MotionClip clip;
    clip.hinge=c.mate==4;
    const auto anchor=worldAnchor(a,b,c.parent,c.target,c.hole,c.offset);
    const auto& r=b.poses[c.parent].rotation;
    // Convert world points from mm to Y-up metres, directions to Y-up only.
    clip.pivot={anchor.x*.001,anchor.z*.001,-anchor.y*.001};
    const Point axis{r[column],r[6+column],-r[3+column]};

    // glTF uses shortest-path quaternion interpolation. Split long turns into
    // arcs of at most 90 degrees so full revolutions preserve their direction.
    const double span=c.upper-c.lower;
    const int steps=clip.hinge ? int(std::ceil(span/90.)) : 1;
    const int intervals=steps*(pingPong ? 2 : 1);
    if (steps<1 || intervals>4096)
        throw std::runtime_error("Reduce joint travel to at most 4096 motion segments.");
    for (int i=0;i<=intervals;++i) {
        const int step=i>steps ? intervals-i : i;
        // The input meshes already include the saved travel and all child
        // transforms. Apply only the change relative to this reference pose.
        const double delta=std::lerp(c.lower,c.upper,double(step)/steps)-c.travel;
        clip.times.push_back(float(seconds*i/intervals));
        if (clip.hinge) {
            const double half=delta*std::numbers::pi/360.;
            for (double d:axis) clip.values.push_back(float(d*std::sin(half)));
            clip.values.push_back(float(std::cos(half)));
        } else {
            for (int j=0;j<3;++j)
                clip.values.push_back(float(clip.pivot[j]+axis[j]*delta*.001));
        }
    }

    std::vector<SceneMesh> parts;
    std::vector<bool> follows(count);
    for (int i=0;i<int(count);++i) {
        const auto& part=a.parts[i];
        if (part.parent< -1 || part.parent>=i)
            throw std::runtime_error("Invalid parent order in the motion assembly.");
        follows[i]=(i==joint) || (part.parent>=0 && follows[part.parent]);
        if (follows[i]) clip.children.push_back(i);
        parts.push_back({b.world[i].get(),part.name,part.rgb});
    }
    writeScene(parts,path,&clip);
}
} // namespace zx
