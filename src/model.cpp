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

struct Import {
  Model &model;
  fs::path folder;
  std::map<const cgltf_image *, int> loaded;
  size_t texels = 0;
  const cgltf_material *previous = nullptr;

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
    // Packages from "rylvo assets fetch ID FOLDER RES" live in FOLDER/ID-RES/.
    auto package = path.parent_path().filename().string();
    auto dash = package.rfind('-');
    std::string hint;
    if (dash != std::string::npos && dash > 0 && path.filename() == "model.gltf") {
      auto resolution = package.substr(dash + 1);
      if (resolution == "1k" || resolution == "2k" || resolution == "4k")
        hint = "; download it with: rylvo assets fetch " + package.substr(0, dash) + " " +
               path.parent_path().parent_path().lexically_normal().string() + " " + resolution;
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
  Import importer{*this, path.parent_path(), {}};
  for (size_t i = 0; i < data->nodes_count; ++i) {
    auto &node = data->nodes[i];
    if (node.mesh)
      nodes.push_back({{"index", i}, {"name", node.name ? node.name : ""}});
  }
  auto scene = data->scene ? data->scene : data->scenes;
  if (hash != std::string::npos) {
    require(selection < data->nodes_count, "node index out of range");
    importer.node(data->nodes[selection]);
  } else if (scene && data->scenes_count) {
    for (size_t i = 0; i < scene->nodes_count; ++i)
      importer.node(*scene->nodes[i]);
  } else {
    for (size_t i = 0; i < data->nodes_count; ++i)
      if (!data->nodes[i].parent)
        importer.node(data->nodes[i]);
  }
  require(!vertices.empty(), "no triangle meshes");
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
size_t Model::bytes() const {
  size_t total = vertices.size() * sizeof(Vertex) + indices.size() * sizeof(uint32_t);
  for (auto &image : images)
    total += image.bytes.size();
  return total;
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
          {"nodes", nodes}};
}
} // namespace rylvo
