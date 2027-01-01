#pragma once
#include "texture.hpp"
#include "world.hpp"
#include <array>

namespace rylvo {
// Column-major 4x4 matrix, as in glTF and OpenGL.
struct Mat4 {
  float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};
Mat4 operator*(const Mat4 &a, const Mat4 &b);
Mat4 compose(Vec t, Quat r, Vec s);
Vec transformPoint(const Mat4 &m, Vec v);
Vec transformVector(const Mat4 &m, Vec v);

struct Model {
  struct Vertex {
    Vec position, normal;
    float u, v;
  };
  struct Part {
    int first, count;
    Vec color{1, 1, 1};
    float opacity = 1, cutoff = -1, roughness = 1, metallic = 1, strength = 1;
    int albedo = -1, normal = -1, metalRough = -1;
  };
  // Vertices in the rest pose: what static consumers (physics, bounds) use.
  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;
  std::vector<Part> parts;
  std::vector<Pixels> images;
  Json nodes = Json::array();
  Vec low, high;

  // Animated models: glTF nodes become joints. Skinned vertices follow up to four
  // joints; vertices of other mesh nodes follow their node rigidly. bind holds the
  // vertices before posing. All empty for static models.
  struct Node {
    int parent = -1;
    bool fixed = false; // Uses matrix instead of translation, rotation and scale
    Mat4 matrix;
    Vec t;
    Quat r;
    Vec s{1, 1, 1};
  };
  struct Joint {
    int node;
    Mat4 inverseBind;
  };
  struct Channel {
    int node, path,
        interpolation; // path: 0 translation, 1 rotation, 2 scale; 0 linear, 1 step, 2 cubic
    std::vector<float> times, values;
  };
  struct Clip {
    std::string name;
    float duration = 0;
    std::vector<Channel> channels;
  };
  struct Layer {
    int clip;
    float time, weight;
  };
  std::vector<Vertex> bind;
  std::vector<std::array<float, 4>> jointIndex, jointWeight;
  std::vector<Node> skeleton;
  std::vector<int> order; // Parents before children
  std::vector<Joint> joints;
  std::vector<Clip> clips;
  int ignoredChannels = 0; // Morph-target weights are not supported
  // Bind-space box of the vertices each joint moves (low > high when it moves none).
  std::vector<std::pair<Vec, Vec>> jointBounds;

  Model() = default; // Empty; filled by generators such as primitive()
  explicit Model(const std::filesystem::path &path);
  size_t bytes() const;
  Json info() const;
  bool skinned() const { return !joints.empty(); }
  int clip(const std::string &name) const;
  // Active layers of an entity's clip playback at a time in seconds.
  std::vector<Layer> layers(const std::vector<ClipPlayback> &playback, double seconds) const;
  // Joint matrices for a pose; weights above 1 are normalised, below 1 the rest pose fills in.
  void palette(const std::vector<Layer> &layers, std::vector<Mat4> &out) const;
  // Box that surely holds the posed model: the union of each joint's box moved by
  // its matrix. Blended vertices lie in the hull of their joints' images, so it is
  // conservative for any pose, at a cost proportional to the joint count.
  void posedBounds(const std::vector<Mat4> &palette, Vec &low, Vec &high) const;
  // Bind vertices moved by a palette.
  void pose(const std::vector<Mat4> &palette, std::vector<Vec> &positions,
            std::vector<Vec> *normals = nullptr) const;
};
} // namespace rylvo
