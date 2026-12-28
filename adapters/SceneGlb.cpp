#include "SceneGlb.h"
#include "Assembly.h"
#include "Sequence.h"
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

// glTF interpolates rotations on the shortest arc. Split multi-turn segments
// into acute arcs and keep both keys for a hold of nonzero duration.
int subdivisions(const MotionTrack& track,size_t key,double degrees) {
    return std::max(1,int(std::ceil(std::abs(track.keys[key].value-track.keys[key-1].value)/degrees)));
}

double chooseStep(const Assembly& a,const std::vector<MotionTrack>& tracks,bool fine) {
    // Smaller steps also reduce the error of importers that normalize a
    // component-wise interpolation instead of using quaternion SLERP.
    for (double step:{6.,10.,15.,30.,45.,90.}) {
        if (!fine && step<90.) continue;
        size_t segments=0;
        for (const auto& track:tracks) {
            const bool hinge=a.parts.at(track.joint).mate==4;
            for (size_t i=1;i<track.keys.size();++i)
                segments+=hinge ? subdivisions(track,i,step) : 1;
        }
        if (segments<=4096) return step;
    }
    throw std::runtime_error("Reduce joint travel to at most 4096 motion segments.");
}

struct JointChannel {
    Point pivot{},base{}; // saved world pivot and parent-relative translation
    int parent=-1;
    std::vector<int32_t> children;
    std::vector<float> times,values;
    bool hinge=false;
    QByteArray name;
    double start=0,stop=0;

    void bake(const Component& c,const MotionTrack& track,const Point& axis,double step) {
        auto sample=[&](double time,double value){
            const float t=float(time);
            if (!std::isfinite(t) || (!times.empty() && t<=times.back()))
                throw std::runtime_error("Separate nearby motion keys so GLB times remain distinct.");
            times.push_back(t);
            // The input meshes already contain every joint's saved travel.
            // Apply just the change relative to that reference configuration.
            const double delta=value-c.travel;
            if (hinge) {
                const double half=delta*std::numbers::pi/360.;
                for (double d:axis) values.push_back(float(d*std::sin(half)));
                values.push_back(float(std::cos(half)));
            } else {
                for (int j=0;j<3;++j) values.push_back(float(base[j]+axis[j]*delta*.001));
            }
        };
        sample(track.keys.front().time,track.keys.front().value);
        for (size_t i=1;i<track.keys.size();++i) {
            const auto& from=track.keys[i-1];
            const auto& to=track.keys[i];
            const int count=hinge ? subdivisions(track,i,step) : 1;
            for (int k=1;k<=count;++k) {
                const double u=double(k)/count;
                sample(std::lerp(from.time,to.time,u),std::lerp(from.value,to.value,u));
            }
        }
        start=times.front();
        stop=times.back();
    }
};

struct MotionClip {
    // TinyGLTF stores non-owning pointers. These arrays must outlive serialization.
    std::vector<JointChannel> joints;
    std::vector<tg3_animation_channel> channels;
    std::vector<tg3_animation_sampler> samplers;
    tg3_animation track{};

    explicit MotionClip(size_t count):joints(count),channels(count),samplers(count) {}

    void attach(std::vector<tg3_node>& nodes,std::vector<int32_t>& roots,
                std::vector<tg3_accessor>& accessors,std::vector<tg3_buffer_view>& views,
                Bytes& data) {
        const int meshCount=int(nodes.size());
        for (int i=0;i<int(joints.size());++i) {
            const auto& joint=joints[i];
            for (auto index:joint.children) {
                if (index>=meshCount) continue; // a nested pivot already has a relative base
                roots[index]=-1;
                for (int j=0;j<3;++j) nodes[index].translation[j]-=joint.pivot[j];
            }
            if (joint.parent<0) roots.push_back(meshCount+i);
            auto& node=nodes.emplace_back();
            node.name={joint.name.constData(),uint32_t(joint.name.size())};
            node.camera=node.skin=node.light=node.emitter=node.mesh=-1;
            node.rotation[3]=1;
            std::fill_n(node.scale,3,1.);
            std::copy(joint.base.begin(),joint.base.end(),node.translation);
            node.children=joint.children.data();
            node.children_count=uint32_t(joint.children.size());

            auto append=[&](const std::vector<float>& samples,int type) {
                auto& field=accessors.emplace_back();
                field.buffer_view=int(views.size());
                field.component_type=TG3_COMPONENT_TYPE_FLOAT;
                field.count=joint.times.size();
                field.type=type;
                auto& view=views.emplace_back();
                view.byte_offset=data.size();
                view.byte_length=samples.size()*sizeof(float);
                push(data,samples.data(),view.byte_length);
                return int(accessors.size())-1;
            };
            auto& sampler=samplers[i];
            sampler.input=append(joint.times,TG3_TYPE_SCALAR);
            sampler.output=append(joint.values,joint.hinge ? TG3_TYPE_VEC4 : TG3_TYPE_VEC3);
            sampler.interpolation={"LINEAR",6};
            auto& input=accessors[sampler.input];
            input.min_values=&joint.start;
            input.max_values=&joint.stop;
            input.min_values_count=input.max_values_count=1;

            auto& channel=channels[i];
            channel.sampler=i;
            channel.target.node=meshCount+i;
            channel.target.path=joint.hinge ? tg3_str{"rotation",8} : tg3_str{"translation",11};
        }
        std::erase(roots,-1);
        track.name=joints.size()==1 ? nodes.back().name : tg3_str{"Zerix sequence",14};
        track.channels=channels.data();
        track.samplers=samplers.data();
        track.channels_count=track.samplers_count=uint32_t(joints.size());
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
void writeTracks(const Assembly& a,const Build& b,const std::vector<MotionTrack>& tracks,
                 bool fine,const std::filesystem::path& path) {
    const int count=int(a.parts.size());
    if (count<1 || count>1024 || b.world.size()!=a.parts.size() ||
        b.local.size()!=a.parts.size() || b.poses.size()!=a.parts.size())
        throw std::runtime_error("Choose a rebuilt assembly for the animation.");
    const double step=chooseStep(a,tracks,fine);
    MotionClip clip(tracks.size());
    std::vector<int> owner(count,-1);
    for (int k=0;k<int(tracks.size());++k) owner.at(tracks[k].joint)=k;

    std::vector<SceneMesh> parts;
    for (int i=0;i<count;++i) {
        const auto& c=a.parts[i];
        if (c.parent< -1 || c.parent>=i)
            throw std::runtime_error("Invalid parent order in the motion assembly.");
        const int parent=c.parent<0 ? -1 : owner[c.parent];
        if (owner[i]<0) {
            owner[i]=parent; // fixed links inherit the nearest driven ancestor
        } else {
            if ((c.mate!=4 && c.mate!=5) || c.parent<0 || !b.local[c.parent])
                throw std::runtime_error("Motion export requires a hinge or slider.");
            const int column=QStringList{"X","Y","Z"}.indexOf(c.axis);
            if (column<0) throw std::runtime_error("Invalid joint axis.");
            auto& joint=clip.joints[owner[i]];
            joint.hinge=c.mate==4;
            joint.parent=parent;
            joint.name=joint.hinge ? "Zerix hinge" : "Zerix slider";
            if (tracks.size()>1) joint.name+=" "+QByteArray::number(i+1);
            const auto anchor=worldAnchor(a,b,c.parent,c.target,c.hole,c.offset);
            const auto& r=b.poses[c.parent].rotation;
            // Each node starts with identity rotation. Thus its axis is the
            // saved world direction, expressed in Y-up coordinates. Nesting
            // then moves both pivot and axis with the parent's animated delta.
            joint.pivot={anchor.x*.001,anchor.z*.001,-anchor.y*.001};
            const Point axis{r[column],r[6+column],-r[3+column]};
            joint.base=joint.pivot;
            if (parent>=0) {
                auto& ancestor=clip.joints[parent];
                ancestor.children.push_back(count+owner[i]);
                for (int j=0;j<3;++j) joint.base[j]-=ancestor.pivot[j];
            }
            joint.bake(c,tracks[owner[i]],axis,step);
        }
        if (owner[i]>=0) clip.joints[owner[i]].children.push_back(i);
        parts.push_back({b.world[i].get(),c.name,c.rgb});
    }
    writeScene(parts,path,&clip);
}
} // namespace

void writeSceneGlb(const std::vector<SceneMesh>& parts,const std::filesystem::path& path) {
    writeScene(parts,path,nullptr);
}

void writeMotionGlb(const Assembly& a,const Build& b,int joint,double seconds,bool pingPong,
                    const std::filesystem::path& path) {
    if (joint<0 || size_t(joint)>=a.parts.size())
        throw std::runtime_error("Select a joint in a rebuilt assembly.");
    const auto& c=a.parts[joint];
    if (!(seconds>=.1 && seconds<=120))
        throw std::runtime_error("Choose a clip duration of 0.1 to 120 seconds.");
    if (!(c.lower>=-1.e6 && c.lower<c.upper && c.upper<=1.e6 &&
          c.lower<=c.travel && c.travel<=c.upper))
        throw std::runtime_error("Choose a valid joint position and increasing limits.");
    MotionTrack track;
    track.joint=joint;
    track.keys={{0,c.lower},{pingPong ? seconds*.5 : seconds,c.upper}};
    if (pingPong) track.keys.push_back({seconds,c.lower});
    writeTracks(a,b,{track},false,path);
}

void writeSequenceGlb(const Assembly& a,const Build& b,const Sequence& sequence,
                      const std::filesystem::path& path) {
    validateSequence(a,sequence);
    writeTracks(a,b,sequence.tracks,true,path);
}
} // namespace zx
