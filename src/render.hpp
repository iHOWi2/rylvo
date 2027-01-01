#pragma once
#include "world.hpp"
#include "context.hpp"

namespace rylvo {
class Renderer {
  Context context;
  struct Target {
    GLuint fbo{}, texture{}, depth{};
    int width{}, height{};
    void bind(int w, int h);
  } image, mirror;
  struct Batch {
    GLuint vao{}, vbo{};
    GLsizei vertices{};
    void upload(const World &world, bool moving);
    void draw() const;
  } scenery, actors;
  GLuint mesh, sky;
  int lastTick = -1;
  void frame(const World &world, int w, int h);

public:
  explicit Renderer(bool visible = false);
  void invalidate() { lastTick = -1; }
  Json capture(const World &world, int w, int h, const std::string &file, int repetitions);
#ifndef __ANDROID__
  void play(World &world);
#endif
};
} // namespace rylvo
