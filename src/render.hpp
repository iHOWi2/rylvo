#pragma once
#include "world.hpp"
#include "context.hpp"
#include <vector>

namespace rylvo {
class Renderer {
  Context context;
  struct Target {
    GLuint fbo{}, texture{}, depth{}, color{};
    int width{}, height{};
    void bind(int w, int h, int samples = 1, bool direct = false);
  } image, mirror, multisample;
  struct Batch {
    GLuint vao{}, vbo{};
    GLsizei vertices{}, landscape{};
    struct Chunk {
      Vec center, extent;
      GLint first, count;
    };
    std::vector<Chunk> chunks;
    struct Draw {
      int depth, first, count;
    };
    std::vector<Draw> visible;
    void upload(const World &world, bool moving);
    int draw(const World &world, float aspect, float focal, float flip);
    void cast() const;
  } scenery, actors;
  GLuint mesh, sky, shadow, reflection, shadowFbo{};
  int visibleTriangles{};
  Vec shadowEye;
  Vec reflectedEye;
  float reflectedYaw{}, reflectedFov{}, reflectedAspect{}, shadowSun{}, shadowDaylight{};
  int samples = 1;
  bool direct = false;
  int lastTick = -1;
  void frame(const World &world, int w, int h);

public:
  explicit Renderer(bool visible = false);
  void invalidate() { lastTick = -1; }
  Json capture(const World &world, int w, int h, const std::string &file, int repetitions,
               bool sweep);
#ifndef __ANDROID__
  void play(World &world);
#endif
};
} // namespace rylvo
