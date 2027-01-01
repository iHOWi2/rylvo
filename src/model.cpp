#include "model.hpp"
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <span>
#define CGLTF_IMPLEMENTATION
#include <cgltf.h>
#define STBI_NO_STDIO
#include <stb_image.h>

namespace rylvo {
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
void require(bool ok, std::string_view message) {
  if (!ok)
    throw std::runtime_error(std::string(message));
}
Bytes readFile(const fs::path &path, size_t limit) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  require(file.good(), "cannot open " + path.string());
  size_t length = size_t(file.tellg());
  require(length > 0 && length <= limit, "empty or oversized asset file");
  Bytes bytes(length);
  file.seekg(0);
  require(bool(file.read(reinterpret_cast<char *>(bytes.data()), length)), "short asset read");
  return bytes;
}
Bytes resource(const fs::path &folder, std::string uri, size_t limit) {
  if (uri.starts_with("data:")) {
    auto marker = uri.find(";base64,");
    require(marker != std::string::npos, "expected base64 data URI");
    auto text = uri.c_str() + marker + 8;
    auto size = std::strcspn(text, "=") * 6 / 8;
    require(size && size <= limit, "invalid embedded file length");
    cgltf_options options{};
    void *data = nullptr;
    require(cgltf_load_buffer_base64(&options, size, text, &data) == cgltf_result_success,
            "bad base64 data");
    std::unique_ptr<void, decltype(&std::free)> memory(data, std::free);
    auto p = static_cast<uint8_t *>(data);
    return {p, p + size};
  }
  uri.resize(cgltf_decode_uri(uri.data()));
  fs::path path(uri);
  require(!path.has_root_path() && uri.find_first_of(":\\") == std::string::npos &&
              uri.find('\0') == std::string::npos,
          "expected local relative URI");
  auto relative = fs::relative(folder / path, folder);
  require(!relative.empty() && *relative.begin() != "..", "dependency outside model folder");
  return readFile(confine(folder / path), limit);
}
Vec cross(Vec a, Vec b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec unit(Vec a) {
  float n = std::sqrt(dot(a, a));
  return n > 0 && std::isfinite(n) ? a * (1 / n) : Vec{0, 1, 0};
}
Vec read(const cgltf_accessor *attribute, size_t i, cgltf_type type) {
  float v[3]{};
  require(attribute->type == type && cgltf_accessor_read_float(attribute, i, v, 3) &&
              std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]),
          "invalid vertex data");
  return {v[0], v[1], v[2]};
}

Quat normalized(Quat q) {
  float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
  return n > 0 && std::isfinite(n) ? Quat{q.x / n, q.y / n, q.z / n, q.w / n} : Quat{};
}
Quat slerp(Quat a, Quat b, float t) {
  float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
  if (d < 0) {
    b = {-b.x, -b.y, -b.z, -b.w};
    d = -d;
  }
  float wa = 1 - t, wb = t;
  if (d < .9995f) {
    float angle = std::acos(std::min(d, 1.f)), sine = std::sin(angle);
    wa = std::sin((1 - t) * angle) / sine;
    wb = std::sin(t * angle) / sine;
  }
  return normalized(
      {a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb});
}
// Value of a channel at time t (glTF linear, step and cubic-spline interpolation).
void sample(const Model::Channel &c, float t, float out[4]) {
  int comps = c.path == 1 ? 4 : 3;
  bool cubic = c.interpolation == 2;
  auto value = [&](size_t k, int which) {
    return &c.values[((cubic ? k * 3 + which : k) * comps)];
  };
  size_t n = c.times.size();
  auto copy = [&](const float *v) { std::copy(v, v + comps, out); };
  if (n == 1 || t <= c.times[0])
    return copy(value(0, 1));
  if (t >= c.times[n - 1])
    return copy(value(n - 1, 1));
  size_t k = size_t(std::upper_bound(c.times.begin(), c.times.end(), t) - c.times.begin()) - 1;
  float dt = c.times[k + 1] - c.times[k], u = dt > 0 ? (t - c.times[k]) / dt : 0;
  if (c.interpolation == 1)
    return copy(value(k, 1));
  if (cubic) {
    float u2 = u * u, u3 = u2 * u;
    const float *p0 = value(k, 1), *m0 = value(k, 2), *p1 = value(k + 1, 1), *m1 = value(k + 1, 0);
    for (int i = 0; i < comps; i++)
      out[i] = (2 * u3 - 3 * u2 + 1) * p0[i] + (u3 - 2 * u2 + u) * dt * m0[i] +
               (-2 * u3 + 3 * u2) * p1[i] + (u3 - u2) * dt * m1[i];
    if (comps == 4) {
      auto q = normalized({out[0], out[1], out[2], out[3]});
      out[0] = q.x, out[1] = q.y, out[2] = q.z, out[3] = q.w;
    }
    return;
  }
  const float *a = value(k, 1), *b = value(k + 1, 1);
  if (comps == 4) {
    auto q = slerp({a[0], a[1], a[2], a[3]}, {b[0], b[1], b[2], b[3]}, u);
    out[0] = q.x, out[1] = q.y, out[2] = q.z, out[3] = q.w;
  } else
    for (int i = 0; i < 3; i++)
      out[i] = a[i] + (b[i] - a[i]) * u;
}

struct Import {
  Import(Model &model, fs::path folder) : model(model), folder(std::move(folder)) {}
  Model &model;
  fs::path folder;
  std::map<const cgltf_image *, int> loaded;
  size_t texels = 0;
  const cgltf_material *previous = nullptr;
  bool skinning = false;            // Keep mesh-space vertices with joint weights
  const cgltf_skin *skin = nullptr; // Skin of the node being imported
  int skinBase = 0, rigid = -1;     // First joint of that skin, or the rigid node's joint
  std::map<const cgltf_skin *, int> skins;

  void applyMask(const fs::path &path) {
    int target = -1;
    for (const auto &part : model.parts) {
      if (part.cutoff < 0 || part.albedo < 0)
        continue;
      if (target >= 0 && target != part.albedo)
        return;
      target = part.albedo;
    }
    if (target < 0 || !fs::exists(path))
      return;
    auto &color = model.images[target];
    auto file = readFile(path, 64u << 20);
    int w, h;
    require(stbi_info_from_memory(file.data(), int(file.size()), &w, &h, nullptr) &&
                w == color.width && h == color.height,
            "invalid alpha map size");
    auto data = stbi_load_from_memory(file.data(), int(file.size()), &w, &h, nullptr, 1);
    require(data, "invalid alpha map");
    for (int i = 0; i < w * h; ++i)
      color.bytes[i * 4 + 3] = data[i];
    stbi_image_free(data);
  }

  int texture(const cgltf_texture_view &view) {
    if (!view.texture)
      return -1;
    auto image = view.texture->image;
    require(image && view.texcoord == 0 && !view.has_transform,
            "expected PNG/JPEG with TEXCOORD_0");
    if (loaded.contains(image))
      return loaded.at(image);
    Bytes file;
    std::span<const uint8_t> bytes;
    if (auto buffer = image->buffer_view)
      bytes = {cgltf_buffer_view_data(buffer), buffer->size};
    else {
      require(image->uri, "missing image data");
      file = resource(folder, image->uri, 64u << 20);
      bytes = file;
    }
    int w, h;
    require(stbi_info_from_memory(bytes.data(), int(bytes.size()), &w, &h, nullptr) && w > 0 &&
                h > 0 && w <= 4096 && h <= 4096 && (texels += size_t(w) * h) <= (32u << 20),
            "invalid or oversized texture");
    auto data = stbi_load_from_memory(bytes.data(), int(bytes.size()), &w, &h, nullptr, 4);
    require(data, "image decode failed");
    std::unique_ptr<void, decltype(&stbi_image_free)> memory(data, stbi_image_free);
    auto &pixels = model.images.emplace_back(w, h);
    std::copy_n(data, pixels.bytes.size(), pixels.bytes.data());
    return loaded[image] = int(model.images.size()) - 1;
  }
  void material(Model::Part &part, const cgltf_material &mat) {
    const auto &p = mat.pbr_metallic_roughness;
    auto c = p.base_color_factor;
    part.color = {c[0], c[1], c[2]};
    part.opacity = c[3];
    if (mat.alpha_mode != cgltf_alpha_mode_opaque)
      part.cutoff = mat.alpha_mode == cgltf_alpha_mode_mask ? mat.alpha_cutoff : .5f;
    part.albedo = texture(p.base_color_texture);
    part.normal = texture(mat.normal_texture);
    part.strength = mat.normal_texture.scale;
    part.metalRough = texture(p.metallic_roughness_texture);
    part.roughness = p.roughness_factor;
    part.metallic = p.metallic_factor;
  }
  void primitive(const cgltf_primitive &p, const float *m) {
    auto pos = cgltf_find_accessor(&p, cgltf_attribute_type_position, 0);
    auto normal = cgltf_find_accessor(&p, cgltf_attribute_type_normal, 0);
    auto uv = cgltf_find_accessor(&p, cgltf_attribute_type_texcoord, 0);
    require(pos && p.type == cgltf_primitive_type_triangles && !p.has_draco_mesh_compression,
            "expected uncompressed triangle mesh");
    auto count = p.indices ? p.indices->count : pos->count;
    auto base = model.vertices.size();
    require(count && count % 3 == 0 && count <= 6000000 - model.indices.size() &&
                pos->count <= 2000000 - base && model.parts.size() < 4096,
            "invalid or oversized mesh");
    int first = int(model.indices.size());
    if (model.parts.empty() || p.material != previous) {
      auto &part = model.parts.emplace_back();
      part.first = first;
      part.count = 0;
      if (p.material)
        material(part, *p.material);
      previous = p.material;
    }
    auto &part = model.parts.back();
    part.count += int(count);
    require(uv || (part.albedo < 0 && part.normal < 0 && part.metalRough < 0),
            "missing TEXCOORD_0");
    Vec x{m[0], m[1], m[2]}, y{m[4], m[5], m[6]}, z{m[8], m[9], m[10]}, origin{m[12], m[13], m[14]};
    Vec nx = cross(y, z), ny = cross(z, x), nz = cross(x, y);
    float sign = dot(nx, x) < 0 ? -1.f : 1.f;
    for (size_t i = 0; i < pos->count; ++i) {
      auto v = read(pos, i, cgltf_type_vec3);
      auto a = origin + x * v.x + y * v.y + z * v.z;
      require(dot(a, a) < 1.e16f, "invalid model transform");
      auto n = normal ? read(normal, i, cgltf_type_vec3) : Vec{};
      auto t = uv ? read(uv, i, cgltf_type_vec2) : Vec{};
      model.vertices.push_back({a, (nx * n.x + ny * n.y + nz * n.z) * sign, t.x, t.y});
    }
    if (skinning) {
      auto js = skin ? cgltf_find_accessor(&p, cgltf_attribute_type_joints, 0) : nullptr;
      auto ws = skin ? cgltf_find_accessor(&p, cgltf_attribute_type_weights, 0) : nullptr;
      require(!skin || (js && ws && js->count == pos->count && ws->count == pos->count &&
                        js->type == cgltf_type_vec4 && ws->type == cgltf_type_vec4),
              "skinned mesh needs JOINTS_0 and WEIGHTS_0");
      for (size_t i = 0; i < pos->count; ++i) {
        std::array<float, 4> index{}, weight{};
        if (skin) {
          cgltf_uint j[4]{};
          float w[4]{};
          require(cgltf_accessor_read_uint(js, i, j, 4) && cgltf_accessor_read_float(ws, i, w, 4),
                  "invalid skin data");
          float sum = 0;
          for (int k = 0; k < 4; k++) {
            require(j[k] < skin->joints_count, "joint index out of range");
            w[k] = std::isfinite(w[k]) && w[k] > 0 ? w[k] : 0;
            sum += w[k];
          }
          for (int k = 0; k < 4; k++) {
            index[k] = float(skinBase + int(j[k]));
            weight[k] = sum > 0 ? w[k] / sum : k == 0;
          }
        } else {
          index[0] = float(rigid);
          weight[0] = 1;
        }
        model.jointIndex.push_back(index);
        model.jointWeight.push_back(weight);
      }
    }
    for (size_t i = 0; i < count; ++i) {
      auto index = p.indices ? cgltf_accessor_read_index(p.indices, i) : i;
      require(index < pos->count, "mesh index out of range");
      model.indices.push_back(uint32_t(base + index));
    }
    if (!normal) {
      for (size_t i = first; i < model.indices.size(); i += 3) {
        auto &a = model.vertices[model.indices[i]], &b = model.vertices[model.indices[i + 1]],
             &c = model.vertices[model.indices[i + 2]];
        Vec n = cross(b.position - a.position, c.position - a.position) * sign;
        for (auto vertex : {&a, &b, &c})
          vertex->normal = vertex->normal + n;
      }
    }
    for (size_t i = base; i < model.vertices.size(); ++i)
      model.vertices[i].normal = unit(model.vertices[i].normal);
  }
  // Animated models keep every mesh in its own space and attach it to joints.
  void animated(const cgltf_node &item, const cgltf_data &data, unsigned depth = 0) {
    require(depth < 128 && !item.has_mesh_gpu_instancing, "expected a shallow hierarchy");
    if (item.mesh) {
      float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
      skin = item.skin;
      if (skin) {
        auto found = skins.find(skin);
        if (found == skins.end()) {
          require(model.joints.size() + skin->joints_count <= 1024, "at most 1024 joints");
          int base = int(model.joints.size());
          for (size_t j = 0; j < skin->joints_count; ++j) {
            Mat4 inverse;
            if (skin->inverse_bind_matrices)
              require(skin->inverse_bind_matrices->type == cgltf_type_mat4 &&
                          cgltf_accessor_read_float(skin->inverse_bind_matrices, j, inverse.m, 16),
                      "invalid inverse bind matrix");
            for (float v : inverse.m)
              require(std::isfinite(v), "invalid inverse bind matrix");
            model.joints.push_back({int(skin->joints[j] - data.nodes), inverse});
          }
          found = skins.emplace(skin, base).first;
        }
        skinBase = found->second;
      } else {
        require(model.joints.size() < 1024, "at most 1024 joints");
        rigid = int(model.joints.size());
        model.joints.push_back({int(&item - data.nodes), Mat4{}});
      }
      for (size_t i = 0; i < item.mesh->primitives_count; ++i)
        primitive(item.mesh->primitives[i], identity);
    }
    for (size_t i = 0; i < item.children_count; ++i)
      animated(*item.children[i], data, depth + 1);
  }
  void rig(const cgltf_data &data) {
    require(data.nodes_count <= 65536, "too many nodes");
    auto &skeleton = model.skeleton;
    skeleton.resize(data.nodes_count);
    for (size_t i = 0; i < data.nodes_count; ++i) {
      const auto &n = data.nodes[i];
      auto &b = skeleton[i];
      b.parent = n.parent ? int(n.parent - data.nodes) : -1;
      b.fixed = n.has_matrix;
      if (n.has_matrix)
        std::copy(n.matrix, n.matrix + 16, b.matrix.m);
      if (n.has_translation)
        b.t = {n.translation[0], n.translation[1], n.translation[2]};
      if (n.has_rotation)
        b.r = normalized({n.rotation[0], n.rotation[1], n.rotation[2], n.rotation[3]});
      if (n.has_scale)
        b.s = {n.scale[0], n.scale[1], n.scale[2]};
      for (float v : {b.t.x, b.t.y, b.t.z, b.s.x, b.s.y, b.s.z})
        require(std::isfinite(v) && std::abs(v) < 1e8f, "invalid node transform");
      for (float v : b.matrix.m)
        require(std::isfinite(v), "invalid node transform");
    }
    std::vector<bool> seen(data.nodes_count);
    for (size_t i = 0; i < data.nodes_count; ++i)
      if (!data.nodes[i].parent) {
        model.order.push_back(int(i));
        seen[i] = true;
      }
    for (size_t k = 0; k < model.order.size(); ++k) {
      const auto &n = data.nodes[model.order[k]];
      for (size_t c = 0; c < n.children_count; ++c) {
        int child = int(n.children[c] - data.nodes);
        require(!seen[child], "node hierarchy is not a tree");
        seen[child] = true;
        model.order.push_back(child);
      }
    }
    require(model.order.size() == data.nodes_count, "node hierarchy is not a tree");
    size_t floats = 0;
    for (size_t a = 0; a < data.animations_count && model.clips.size() < 256; ++a) {
      const auto &animation = data.animations[a];
      Model::Clip clip;
      clip.name = animation.name && *animation.name ? animation.name : "clip" + std::to_string(a);
      while (model.clip(clip.name) >= 0)
        clip.name += "_" + std::to_string(a);
      for (size_t c = 0; c < animation.channels_count; ++c) {
        const auto &channel = animation.channels[c];
        if (!channel.target_node || channel.target_path == cgltf_animation_path_type_weights ||
            channel.target_path == cgltf_animation_path_type_invalid) {
          model.ignoredChannels++;
          continue;
        }
        Model::Channel out;
        out.node = int(channel.target_node - data.nodes);
        require(!skeleton[out.node].fixed, "animated node uses a matrix");
        out.path = channel.target_path == cgltf_animation_path_type_translation ? 0
                   : channel.target_path == cgltf_animation_path_type_rotation  ? 1
                                                                                : 2;
        const auto &sampler = *channel.sampler;
        out.interpolation = sampler.interpolation == cgltf_interpolation_type_step           ? 1
                            : sampler.interpolation == cgltf_interpolation_type_cubic_spline ? 2
                                                                                             : 0;
        int comps = out.path == 1 ? 4 : 3, per = out.interpolation == 2 ? 3 : 1;
        require(sampler.input && sampler.output && sampler.input->type == cgltf_type_scalar &&
                    sampler.output->type == (comps == 4 ? cgltf_type_vec4 : cgltf_type_vec3) &&
                    sampler.output->count == sampler.input->count * per,
                "invalid animation sampler");
        floats += sampler.input->count * (1 + comps * per);
        require(floats <= 16000000, "animation data exceeds the limit");
        out.times.resize(sampler.input->count);
        for (size_t k = 0; k < out.times.size(); ++k) {
          require(cgltf_accessor_read_float(sampler.input, k, &out.times[k], 1) &&
                      std::isfinite(out.times[k]) && out.times[k] >= 0 && out.times[k] <= 86400 &&
                      (!k || out.times[k] >= out.times[k - 1]),
                  "animation times must be increasing seconds");
        }
        out.values.resize(sampler.output->count * comps);
        for (size_t k = 0; k < sampler.output->count; ++k) {
          require(cgltf_accessor_read_float(sampler.output, k, &out.values[k * comps], comps),
                  "invalid animation values");
          for (int i = 0; i < comps; i++)
            require(std::isfinite(out.values[k * comps + i]) &&
                        std::abs(out.values[k * comps + i]) < 1e8f,
                    "invalid animation values");
        }
        clip.duration = std::max(clip.duration, out.times.back());
        clip.channels.push_back(std::move(out));
      }
      model.clips.push_back(std::move(clip));
    }
  }
  void node(const cgltf_node &item, unsigned depth = 0) {
    require(depth < 128 && !item.skin && !item.has_mesh_gpu_instancing,
            "expected static scene with shallow hierarchy");
    if (item.mesh) {
      float transform[16];
      cgltf_node_transform_world(&item, transform);
      for (size_t i = 0; i < item.mesh->primitives_count; ++i)
        primitive(item.mesh->primitives[i], transform);
    }
    for (size_t i = 0; i < item.children_count; ++i)
      node(*item.children[i], depth + 1);
  }
};
} // namespace

Model::Model(const fs::path &source) try {
  std::string name = source.filename().string();
  auto hash = name.rfind('#');
  size_t selection = 0;
  if (hash != std::string::npos) {
    auto end = name.data() + name.size();
    auto parsed = std::from_chars(name.data() + hash + 1, end, selection);
    require(parsed.ec == std::errc{} && parsed.ptr == end, "expected #node-index");
  }
  auto path = source.parent_path() / name.substr(0, hash);
  if (!fs::exists(path)) {
    // Poly Haven packages from "rylvo assets fetch polyhaven:ID FOLDER" live in FOLDER/ID-RES/.
    auto package = path.parent_path().filename().string();
    auto dash = package.rfind('-');
    std::string hint;
    if (dash != std::string::npos && dash > 0 && path.filename() == "model.gltf") {
      auto resolution = package.substr(dash + 1);
      if (resolution == "1k" || resolution == "2k" || resolution == "4k")
        hint = "; download it with: rylvo assets fetch polyhaven:" + package.substr(0, dash) + " " +
               path.parent_path().parent_path().lexically_normal().string() + " --resolution " +
               resolution;
    }
    throw Error("not_found", "missing file " + path.lexically_normal().string() + hint);
  }
  auto file = readFile(path, 128u << 20);
  cgltf_options options{};
  cgltf_data *data = nullptr;
  require(cgltf_parse(&options, file.data(), file.size(), &data) == cgltf_result_success,
          "expected glTF 2.0 or GLB; use assets convert for other formats");
  std::unique_ptr<cgltf_data, decltype(&cgltf_free)> owner(data, cgltf_free);
  require(!data->extensions_required_count, "required glTF extension not supported");
  std::vector<Bytes> external;
  size_t budget = 128u << 20;
  for (size_t i = 0; i < data->buffers_count; ++i) {
    auto &b = data->buffers[i];
    require(b.size && b.size <= budget, "buffer exceeds size limit");
    if (b.uri) {
      auto &bytes = external.emplace_back(resource(path.parent_path(), b.uri, budget));
      require(bytes.size() >= b.size, "truncated buffer");
      b.data = bytes.data();
    } else {
      require(!i && data->bin && b.size <= data->bin_size, "missing binary chunk");
      // Copy the GLB chunk so accessor alignment depends on the allocation, not the file layout.
      auto bin = static_cast<const uint8_t *>(data->bin);
      b.data = external.emplace_back(bin, bin + b.size).data();
    }
    budget -= external.back().size();
  }
  for (size_t i = 0; i < data->buffer_views_count; ++i) {
    auto &v = data->buffer_views[i];
    require(v.buffer && v.offset <= v.buffer->size && v.size <= v.buffer->size - v.offset &&
                !v.has_meshopt_compression,
            "invalid or compressed buffer view");
  }
  for (size_t i = 0; i < data->accessors_count; ++i) {
    auto &a = data->accessors[i];
    require(!a.is_sparse && a.buffer_view && a.count && a.count <= 6000000 && a.stride <= 252 &&
                a.offset <= a.buffer_view->size,
            "invalid or sparse accessor");
    // glTF requires component-aligned offsets and strides; misaligned reads are undefined.
    auto component = cgltf_component_size(a.component_type);
    require(component && (a.buffer_view->offset + a.offset) % component == 0 &&
                a.stride % component == 0,
            "misaligned accessor");
  }
  require(cgltf_validate(data) == cgltf_result_success, "invalid glTF structure");
  Import importer(*this, path.parent_path());
  for (size_t i = 0; i < data->nodes_count; ++i) {
    auto &node = data->nodes[i];
    if (node.mesh)
      nodes.push_back({{"index", i}, {"name", node.name ? node.name : ""}});
  }
  auto scene = data->scene ? data->scene : data->scenes;
  // Files with animations or skins keep their hierarchy; a #node selection is baked static.
  bool animate = hash == std::string::npos && (data->animations_count || data->skins_count);
  importer.skinning = animate;
  auto visit = [&](const cgltf_node &node) {
    if (animate)
      importer.animated(node, *data);
    else
      importer.node(node);
  };
  if (hash != std::string::npos) {
    require(selection < data->nodes_count, "node index out of range");
    visit(data->nodes[selection]);
  } else if (scene && data->scenes_count) {
    for (size_t i = 0; i < scene->nodes_count; ++i)
      visit(*scene->nodes[i]);
  } else {
    for (size_t i = 0; i < data->nodes_count; ++i)
      if (!data->nodes[i].parent)
        visit(data->nodes[i]);
  }
  require(!vertices.empty(), "no triangle meshes");
  if (animate) {
    importer.rig(*data);
    bind = vertices;
    jointBounds.assign(joints.size(), {Vec{1e30f, 1e30f, 1e30f}, Vec{-1e30f, -1e30f, -1e30f}});
    for (size_t i = 0; i < bind.size(); ++i)
      for (int k = 0; k < 4; k++) {
        if (jointWeight[i][k] <= 0)
          continue;
        auto &[lo, hi] = jointBounds[size_t(jointIndex[i][k])];
        Vec p = bind[i].position;
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
      }
    std::vector<Mat4> rest;
    palette({}, rest);
    std::vector<Vec> positions, normals;
    pose(rest, positions, &normals);
    for (size_t i = 0; i < vertices.size(); ++i) {
      require(dot(positions[i], positions[i]) < 1.e16f, "invalid model transform");
      vertices[i].position = positions[i];
      vertices[i].normal = normals[i];
    }
  }
  if (path.filename() == "model.gltf")
    importer.applyMask(path.parent_path() / "rylvo-alpha.png");
  low = high = vertices.front().position;
  for (const auto &vertex : vertices) {
    Vec p = vertex.position;
    low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
    high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
  }
} catch (const Error &) {
  throw;
} catch (const std::exception &error) {
  throw std::runtime_error(source.string() + ": " + error.what());
}
Mat4 operator*(const Mat4 &a, const Mat4 &b) {
  Mat4 r;
  for (int c = 0; c < 4; c++)
    for (int row = 0; row < 4; row++) {
      float v = 0;
      for (int k = 0; k < 4; k++)
        v += a.m[k * 4 + row] * b.m[c * 4 + k];
      r.m[c * 4 + row] = v;
    }
  return r;
}
Mat4 compose(Vec t, Quat q, Vec s) {
  float x = q.x, y = q.y, z = q.z, w = q.w;
  Mat4 m;
  m.m[0] = (1 - 2 * (y * y + z * z)) * s.x;
  m.m[1] = 2 * (x * y + z * w) * s.x;
  m.m[2] = 2 * (x * z - y * w) * s.x;
  m.m[4] = 2 * (x * y - z * w) * s.y;
  m.m[5] = (1 - 2 * (x * x + z * z)) * s.y;
  m.m[6] = 2 * (y * z + x * w) * s.y;
  m.m[8] = 2 * (x * z + y * w) * s.z;
  m.m[9] = 2 * (y * z - x * w) * s.z;
  m.m[10] = (1 - 2 * (x * x + y * y)) * s.z;
  m.m[12] = t.x, m.m[13] = t.y, m.m[14] = t.z;
  return m;
}
Vec transformPoint(const Mat4 &m, Vec v) {
  return {m.m[0] * v.x + m.m[4] * v.y + m.m[8] * v.z + m.m[12],
          m.m[1] * v.x + m.m[5] * v.y + m.m[9] * v.z + m.m[13],
          m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z + m.m[14]};
}
Vec transformVector(const Mat4 &m, Vec v) {
  return {m.m[0] * v.x + m.m[4] * v.y + m.m[8] * v.z, m.m[1] * v.x + m.m[5] * v.y + m.m[9] * v.z,
          m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z};
}
int Model::clip(const std::string &name) const {
  for (size_t i = 0; i < clips.size(); ++i)
    if (clips[i].name == name)
      return int(i);
  return -1;
}
std::vector<Model::Layer> Model::layers(const std::vector<ClipPlayback> &playback, double t) const {
  std::vector<Layer> result;
  for (const auto &p : playback) {
    int index = clip(p.name);
    if (index < 0 || t < p.start)
      continue;
    float w = p.weight;
    if (p.fadeIn > 0)
      w *= std::clamp(float((t - p.start) / p.fadeIn), 0.f, 1.f);
    if (p.end)
      w *= p.fadeOut > 0 ? std::clamp(float((*p.end - t) / p.fadeOut), 0.f, 1.f)
                         : (t < *p.end ? 1.f : 0.f);
    if (w <= 0)
      continue;
    double duration = clips[index].duration, local = (t - p.start) * p.speed + p.offset;
    if (duration <= 0)
      local = 0;
    else if (p.loop) {
      local = std::fmod(local, duration);
      if (local < 0)
        local += duration;
    } else
      local = std::clamp(local, 0.0, duration);
    result.push_back({index, float(local), w});
  }
  return result;
}
void Model::palette(const std::vector<Layer> &layers, std::vector<Mat4> &out) const {
  size_t n = skeleton.size();
  std::vector<Vec> t(n), s(n);
  std::vector<Quat> r(n);
  for (size_t i = 0; i < n; ++i)
    t[i] = skeleton[i].t, r[i] = skeleton[i].r, s[i] = skeleton[i].s;
  float total = 0;
  for (const auto &layer : layers)
    total += std::max(layer.weight, 0.f);
  if (total > 0) {
    // Weights above 1 are normalised; below 1 the rest pose makes up the difference.
    float scale = total > 1 ? 1 / total : 1, restWeight = total > 1 ? 0 : 1 - total;
    std::vector<Vec> at(n), as(n);
    std::vector<Quat> ar(n, Quat{0, 0, 0, 0});
    auto add = [&](size_t i, Vec lt, Quat lr, Vec ls, float w) {
      at[i] = at[i] + lt * w;
      as[i] = as[i] + ls * w;
      if (ar[i].x * lr.x + ar[i].y * lr.y + ar[i].z * lr.z + ar[i].w * lr.w < 0)
        lr = {-lr.x, -lr.y, -lr.z, -lr.w};
      ar[i] = {ar[i].x + lr.x * w, ar[i].y + lr.y * w, ar[i].z + lr.z * w, ar[i].w + lr.w * w};
    };
    std::vector<Vec> lt(n), ls(n);
    std::vector<Quat> lr(n);
    for (const auto &layer : layers) {
      if (layer.weight <= 0)
        continue;
      lt = t, lr = r, ls = s;
      for (const auto &channel : clips[layer.clip].channels) {
        float v[4];
        sample(channel, layer.time, v);
        if (channel.path == 0)
          lt[channel.node] = {v[0], v[1], v[2]};
        else if (channel.path == 1)
          lr[channel.node] = normalized({v[0], v[1], v[2], v[3]});
        else
          ls[channel.node] = {v[0], v[1], v[2]};
      }
      for (size_t i = 0; i < n; ++i)
        add(i, lt[i], lr[i], ls[i], layer.weight * scale);
    }
    for (size_t i = 0; i < n; ++i) {
      if (restWeight > 0)
        add(i, t[i], r[i], s[i], restWeight);
      t[i] = at[i], s[i] = as[i];
      float length = ar[i].x * ar[i].x + ar[i].y * ar[i].y + ar[i].z * ar[i].z + ar[i].w * ar[i].w;
      if (length > 1e-12f)
        r[i] = normalized(ar[i]);
    }
  }
  std::vector<Mat4> global(n);
  for (int i : order) {
    const auto &node = skeleton[i];
    Mat4 local = node.fixed ? node.matrix : compose(t[i], r[i], s[i]);
    global[i] = node.parent >= 0 ? global[node.parent] * local : local;
  }
  out.resize(joints.size());
  for (size_t j = 0; j < joints.size(); ++j)
    out[j] = global[joints[j].node] * joints[j].inverseBind;
}
void Model::posedBounds(const std::vector<Mat4> &palette, Vec &low, Vec &high) const {
  low = {1e30f, 1e30f, 1e30f};
  high = {-1e30f, -1e30f, -1e30f};
  for (size_t j = 0; j < jointBounds.size() && j < palette.size(); ++j) {
    const auto &[lo, hi] = jointBounds[j];
    if (lo.x > hi.x)
      continue;
    const auto &m = palette[j];
    // Arvo's method: each output axis sums the smaller and larger of every term, computed
    // from the box corners directly so huge boxes keep their small edges exact.
    float lower[3], upper[3], a[3] = {lo.x, lo.y, lo.z}, b[3] = {hi.x, hi.y, hi.z};
    for (int r = 0; r < 3; r++) {
      lower[r] = upper[r] = m.m[12 + r];
      for (int c = 0; c < 3; c++) {
        float p = m.m[c * 4 + r] * a[c], q = m.m[c * 4 + r] * b[c];
        lower[r] += std::min(p, q);
        upper[r] += std::max(p, q);
      }
    }
    low = {std::min(low.x, lower[0]), std::min(low.y, lower[1]), std::min(low.z, lower[2])};
    high = {std::max(high.x, upper[0]), std::max(high.y, upper[1]), std::max(high.z, upper[2])};
  }
  if (low.x > high.x)
    low = high = {};
}
void Model::pose(const std::vector<Mat4> &palette, std::vector<Vec> &positions,
                 std::vector<Vec> *normals) const {
  positions.resize(bind.size());
  if (normals)
    normals->resize(bind.size());
  if (palette.size() < joints.size()) // Not a palette of this model: leave the bind pose.
    for (size_t i = 0; i < bind.size(); ++i) {
      positions[i] = bind[i].position;
      if (normals)
        (*normals)[i] = bind[i].normal;
    }
  if (palette.size() < joints.size())
    return;
  for (size_t i = 0; i < bind.size(); ++i) {
    Mat4 m; // Blended joint matrix, as the vertex shader computes it
    for (float &x : m.m)
      x = 0;
    for (int k = 0; k < 4; k++) {
      float w = jointWeight[i][k];
      if (w <= 0)
        continue;
      const auto &joint = palette[size_t(jointIndex[i][k])];
      for (int e = 0; e < 16; e++)
        m.m[e] += joint.m[e] * w;
    }
    positions[i] = transformPoint(m, bind[i].position);
    if (normals) { // Cofactor of the linear part: correct under non-uniform scale
      Vec x{m.m[0], m.m[1], m.m[2]}, y{m.m[4], m.m[5], m.m[6]}, z{m.m[8], m.m[9], m.m[10]};
      Vec cx = cross(y, z), cy = cross(z, x), cz = cross(x, y);
      const auto &n = bind[i].normal;
      (*normals)[i] = unit((cx * n.x + cy * n.y + cz * n.z) * (dot(cx, x) < 0 ? -1.f : 1.f));
    }
  }
}
size_t Model::bytes() const {
  // Everything the model keeps resident: geometry, textures, skeleton and animation.
  size_t total = vertices.size() * sizeof(Vertex) + indices.size() * sizeof(uint32_t) +
                 parts.size() * sizeof(Part) + bind.size() * sizeof(Vertex) +
                 jointIndex.size() * sizeof(jointIndex[0]) +
                 jointWeight.size() * sizeof(jointWeight[0]) + skeleton.size() * sizeof(Node) +
                 order.size() * sizeof(int) + joints.size() * sizeof(Joint) +
                 jointBounds.size() * sizeof(jointBounds[0]);
  for (const auto &image : images)
    total += image.bytes.size();
  for (const auto &clip : clips) {
    total += sizeof(Clip) + clip.name.size();
    for (const auto &channel : clip.channels)
      total += sizeof(Channel) + (channel.times.size() + channel.values.size()) * sizeof(float);
  }
  return total + nodes.dump().size();
}
Json Model::info() const {
  return {{"vertices", vertices.size()},
          {"triangles", indices.size() / 3},
          {"parts", parts.size()},
          {"textures", images.size()},
          {"min", low},
          {"max", high},
          {"size", high - low},
          {"bytes", bytes()},
          {"nodes", nodes},
          {"animated", skinned()},
          {"joints", joints.size()},
          {"clips", [&] {
             auto list = Json::array();
             for (const auto &c : clips)
               list.push_back(
                   {{"name", c.name}, {"duration", c.duration}, {"channels", c.channels.size()}});
             return list;
           }()}};
}
} // namespace rylvo
