#include "render.hpp"
#include "mesh.hpp"
#include "shaders.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#ifndef __ANDROID__
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#endif

namespace rylvo {
namespace {
GLuint shader(GLenum type, const char *source) {
#ifdef __ANDROID__
  const char *version = "#version 300 es\nprecision highp float;\n";
#else
  const char *version = "#version 330 core\n";
#endif
  auto id = glCreateShader(type);
  const char *sources[] = {version, source};
  glShaderSource(id, 2, sources, nullptr);
  glCompileShader(id);
  GLint ok;
  glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[2048]{};
    glGetShaderInfoLog(id, sizeof(log), nullptr, log);
    throw std::runtime_error(log);
  }
  return id;
}
GLuint program(const char *vs, const char *fs) {
  auto p = glCreateProgram();
  auto v = shader(GL_VERTEX_SHADER, vs), f = shader(GL_FRAGMENT_SHADER, fs);
  glAttachShader(p, v);
  glAttachShader(p, f);
  glLinkProgram(p);
  glDeleteShader(v);
  glDeleteShader(f);
  GLint ok;
  glGetProgramiv(p, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[2048]{};
    glGetProgramInfoLog(p, sizeof(log), nullptr, log);
    throw std::runtime_error(log);
  }
  return p;
}
} // namespace
Renderer::Renderer(bool visible)
    : context(visible), mesh(program(shaders::mesh, shaders::surface)),
      sky(program(shaders::fullscreen, shaders::sky)) {}

void Renderer::Target::bind(int w, int h) {
  if (!fbo) {
    glGenFramebuffers(1, &fbo);
    glGenTextures(1, &texture);
    glGenRenderbuffers(1, &depth);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(0, 0, w, h);
  if (width == w && height == h)
    return;
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  glBindRenderbuffer(GL_RENDERBUFFER, depth);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    throw std::runtime_error("incomplete framebuffer");
  width = w;
  height = h;
}
void Renderer::Batch::upload(const World &world, bool moving) {
  if (!vao) {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
  }
  auto data = geometry(world, moving);
  vertices = static_cast<GLsizei>(data.size());
  glBindVertexArray(vao);
  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glBufferData(GL_ARRAY_BUFFER, vertices * sizeof(Vertex), data.data(),
               moving ? GL_STREAM_DRAW : GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        reinterpret_cast<void *>(offsetof(Vertex, color)));
}
void Renderer::Batch::draw() const {
  if (!vertices)
    return;
  glBindVertexArray(vao);
  glDrawArrays(GL_TRIANGLES, 0, vertices);
}
void Renderer::frame(const World &world, int w, int h) {
  if (lastTick < 0)
    scenery.upload(world, false);
  if (lastTick != world.tick)
    actors.upload(world, true);
  lastTick = world.tick;
  float angle = world.yaw * .017453293f;
  for (auto p : {mesh, sky}) {
    glUseProgram(p);
    glUniform1f(glGetUniformLocation(p, "aspect"), float(w) / h);
    glUniform1f(glGetUniformLocation(p, "sun"), world.sun);
    glUniform2f(glGetUniformLocation(p, "rotation"), std::cos(angle), std::sin(angle));
  }
  auto draw = [&](float flip) {
    glUseProgram(mesh);
    glEnable(GL_DEPTH_TEST);
    glUniform1f(glGetUniformLocation(mesh, "mirror"), flip);
    glUniform3f(glGetUniformLocation(mesh, "eye"), world.camera.x, world.camera.y, world.camera.z);
    scenery.draw();
    actors.draw();
  };
  mirror.bind(w / 2, h / 2);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  draw(-1);
  image.bind(w, h);
  glClear(GL_DEPTH_BUFFER_BIT);
  glDisable(GL_DEPTH_TEST);
  glUseProgram(sky);
  glUniform1f(glGetUniformLocation(sky, "time"), world.tick / 60.f);
  glBindTexture(GL_TEXTURE_2D, mirror.texture);
  glBindVertexArray(scenery.vao);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  draw(1);
  if (glGetError() != GL_NO_ERROR)
    throw std::runtime_error("OpenGL frame error");
}
Json Renderer::capture(const World &world, int w, int h, const std::string &file, int repetitions) {
  using clock = std::chrono::steady_clock;
  auto simulated = world;
  frame(world, w, h);
  glFinish();
  auto start = clock::now();
  for (int i = 0; i < repetitions; i++) {
    if (file.empty())
      simulated.step(1);
    frame(simulated, w, h);
  }
  glFinish();
  double ms = std::chrono::duration<double, std::milli>(clock::now() - start).count() / repetitions;
  Json stats = {{"gpu", reinterpret_cast<const char *>(glGetString(GL_RENDERER))},
                {"width", w},
                {"height", h},
                {"triangles", (scenery.vertices + actors.vertices) / 3},
                {"frames", repetitions},
                {"mean_ms", ms}};
  if (file.empty())
    invalidate();
  else {
    std::vector<unsigned char> data(w * h * 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
    if (glGetError() != GL_NO_ERROR)
      throw std::runtime_error("readback failed");
    stbi_flip_vertically_on_write(1);
    if (!stbi_write_png(file.c_str(), w, h, 4, data.data(), w * 4))
      throw std::runtime_error("cannot write " + file);
    stats["file"] = file;
  }
  return stats;
}
#ifndef __ANDROID__
void Renderer::play(World &world) {
  auto *window = context.window;
  auto down = [&](int k) { return glfwGetKey(window, k) == GLFW_PRESS; };
  double prev = glfwGetTime(), left = 0;
  while (!glfwWindowShouldClose(window) && !down(GLFW_KEY_ESCAPE)) {
    glfwPollEvents();
    double now = glfwGetTime();
    float dt = float(std::min(.1, now - prev));
    prev = now;
    world.yaw =
        std::remainder(world.yaw + dt * 55 * (down(GLFW_KEY_RIGHT) - down(GLFW_KEY_LEFT)), 360.f);
    float a = world.yaw * .017453293f;
    Vec forward{std::sin(a), 0, -std::cos(a)}, right{std::cos(a), 0, std::sin(a)};
    world.camera = world.camera + forward * (dt * 7 * (down(GLFW_KEY_W) - down(GLFW_KEY_S))) +
                   right * (dt * 7 * (down(GLFW_KEY_D) - down(GLFW_KEY_A)));
    left += dt * 60;
    if (left >= 1) {
      world.step(int(left));
      left -= int(left);
    }
    int w, h;
    glfwGetFramebufferSize(window, &w, &h);
    if (w < 2 || h < 2) {
      glfwWaitEventsTimeout(.1);
      continue;
    }
    frame(world, w, h);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glfwSwapBuffers(window);
  }
}
#endif
} // namespace rylvo
