#include "adapters/Gltf.h"
#include "tiny_gltf_v3.h"
#include <QSaveFile>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace zx {
namespace {
double linear(unsigned channel) {
    const double s = (channel & 255) / 255.0;
    return s <= .04045 ? s/12.92 : std::pow((s+.055)/1.055, 2.4);
}
}

void writeGlb(const Geometry& geometry, const std::filesystem::path& path, unsigned rgb) {
    static_assert(std::endian::native == std::endian::little && sizeof(float) == 4);
    if (!geometry.valid || geometry.triangles.empty() || geometry.triangles.size() > 2000000)
        throw std::runtime_error("GLB requires a valid mesh of 1 to 2,000,000 triangles.");

    // Keep vertices split at every triangle to preserve exact planar normals.
    std::vector<float> data;
    data.reserve(18 * geometry.triangles.size());
    const double inf = std::numeric_limits<double>::infinity();
    double lo[] = {inf, inf, inf}, hi[] = {-inf, -inf, -inf};
    for (const Triangle& triangle : geometry.triangles) {
        const auto n = triangle.normal;
        const double norm = std::hypot(n.x, n.y, n.z);
        if (!std::isfinite(norm) || norm < 1e-12)
            throw std::runtime_error("Invalid normal for GLB.");
        for (auto v : {triangle.a, triangle.b, triangle.c}) {
            const double p[] = {v.x*.001, v.z*.001, -v.y*.001};
            for (int i=0; i<3; ++i) {
                if (!std::isfinite(p[i]) || std::abs(p[i]) > std::numeric_limits<float>::max())
                    throw std::runtime_error("Invalid vertex for GLB.");
                data.push_back(static_cast<float>(p[i]));
                lo[i] = std::min(lo[i], double(data.back()));
                hi[i] = std::max(hi[i], double(data.back()));
            }
            data.push_back(float(n.x/norm));
            data.push_back(float(n.z/norm));
            data.push_back(float(-n.y/norm));
        }
    }
    tg3_buffer buffer{};
    buffer.byte_length = data.size() * sizeof(float);
    buffer.data = {reinterpret_cast<const uint8_t*>(data.data()), buffer.byte_length};
    tg3_buffer_view view{};
    view.byte_length = buffer.byte_length;
    view.byte_stride = 6 * sizeof(float);
    view.target = TG3_TARGET_ARRAY_BUFFER;
    tg3_accessor attributes[2]{};
    for (auto &a : attributes) {
        a.type = TG3_TYPE_VEC3;
        a.component_type = TG3_COMPONENT_TYPE_FLOAT;
        a.count = data.size()/6;
    }
    attributes[1].byte_offset = 3 * sizeof(float);
    attributes[0].min_values = lo;
    attributes[0].max_values = hi;
    attributes[0].min_values_count = attributes[0].max_values_count = 3;
    tg3_material material{};
    material.alpha_mode = {"OPAQUE", 6};
    material.alpha_cutoff = .5;
    material.normal_texture.index = material.occlusion_texture.index = material.emissive_texture.index = -1;
    auto& pbr = material.pbr_metallic_roughness;
    pbr.base_color_texture.index = pbr.metallic_roughness_texture.index = -1;
    for (int i=0; i<3; ++i)
        pbr.base_color_factor[i] = linear(rgb >> (16-8*i));
    pbr.base_color_factor[3] = 1;
    pbr.metallic_factor = .57;
    pbr.roughness_factor = .29;

    const tg3_str_int_pair layout[] = {{{"POSITION", 8}, 0}, {{"NORMAL", 6}, 1}};
    tg3_primitive primitive{};
    primitive.attributes = layout;
    primitive.attributes_count = 2;
    primitive.indices = -1;
    primitive.mode = TG3_MODE_TRIANGLES;
    tg3_mesh mesh{};
    mesh.primitives = &primitive;
    mesh.primitives_count = 1;
    tg3_node node{};
    node.name = {"Zerix Part", 10};
    node.camera = node.skin = node.light = node.emitter = -1;
    node.rotation[3] = 1;
    std::fill_n(node.scale, 3, 1.);
    const int32_t root = 0;
    tg3_scene scene{};
    scene.nodes = &root;
    scene.nodes_count = 1;

    tg3_model model{};
    model.asset.generator = {"Zerix", 5};
    model.asset.version = {"2.0", 3};
    model.buffers = &buffer;
    model.buffer_views = &view;
    model.accessors = attributes;
    model.accessors_count = 2;
    model.materials = &material;
    model.meshes = &mesh;
    model.nodes = &node;
    model.scenes = &scene;
    model.buffers_count = model.buffer_views_count = model.materials_count = 1;
    model.meshes_count = model.nodes_count = model.scenes_count = 1;
    if (tg3_validate(&model, TG3_STRICT, nullptr) != TG3_OK)
        throw std::runtime_error("TinyGLTF rejected this model.");

    tg3_write_options options{};
    tg3_write_options_init(&options);
    options.write_binary = 1;
    options.embed_buffers = 0;
    uint8_t *bytes = nullptr;
    uint64_t size = 0;
    if (tg3_write_to_memory(&model, nullptr, &bytes, &size, &options) != TG3_OK)
        throw std::runtime_error("TinyGLTF could not serialize this mesh.");
    auto release = [&options](uint8_t *b){ tg3_write_free(b, &options); };
    std::unique_ptr<uint8_t, decltype(release)> output(bytes, release);
    QSaveFile file(QString::fromUtf8(path.u8string().c_str()));
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(reinterpret_cast<const char*>(bytes), qint64(size)) != qint64(size) ||
        !file.commit())
        throw std::runtime_error("Could not save GLB. Check the destination and file permissions.");
}
} // namespace zx
