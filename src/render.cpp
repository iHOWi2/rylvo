#include "render.hpp"
#include "effects.hpp"
#include <fstream>
#include "mesh.hpp"
#include "shaders.hpp"
#include "texture.hpp"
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
constexpr int shadowSize = 1024;
void checkGL(const char *stage) {
  if (auto error = glGetError(); error != GL_NO_ERROR)
    throw std::runtime_error(std::string(stage) + ": GL error " + std::to_string(error));
}
GLuint shader(GLenum type, const char *source) {
#ifdef __ANDROID__
  const char *version =
      "#version 300 es\nprecision highp float;\nprecision highp sampler2DShadow;\n";
#else
  const char *version = "#version 330 core\n";
#endif
  auto id = glCreateShader(type);
  const char *sources[] = {version, shaders::lighting, source};
  glShaderSource(id, 3, sources, nullptr);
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
void uploadTexture(int slot, const Pixels &pixels, bool repeatY) {
  GLuint texture;
  glGenTextures(1, &texture);
  glActiveTexture(GL_TEXTURE0 + slot);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeatY ? GL_REPEAT : GL_CLAMP_TO_EDGE);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pixels.width, pixels.height, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, pixels.bytes.data());
  glGenerateMipmap(GL_TEXTURE_2D);
}
} // namespace
Renderer::Renderer(bool visible)
    : context(visible), mesh(program(shaders::mesh, shaders::surface)),
      sky(program(shaders::fullscreen, shaders::sky)),
      shadow(program(shaders::caster, shaders::depth)),
      reflection(program(shaders::mesh, shaders::reflection)) {
  GLint limit;
  glGetIntegerv(GL_MAX_SAMPLES, &limit);
  samples = std::clamp(limit, 1, 4);
#ifdef __ANDROID__
  direct = samples > 1 && Context::multisampleTexture && Context::multisampleStorage;
#endif
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
  uploadTexture(1, pineAtlas(), false);
  uploadTexture(2, noiseMap(), true);
  uploadTexture(3, panorama(limit), false);
  uploadTexture(4, stone(), true);
  uploadTexture(5, meadow(), true);
  GLuint map;
  glGenTextures(1, &map);
  glActiveTexture(GL_TEXTURE6);
  glBindTexture(GL_TEXTURE_2D, map);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadowSize, shadowSize, 0,
               GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
  glGenFramebuffers(1, &shadowFbo);
  glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, map, 0);
  GLenum none = GL_NONE;
  glDrawBuffers(1, &none);
  glReadBuffer(GL_NONE);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    throw std::runtime_error("shadow framebuffer incomplete");
  glActiveTexture(GL_TEXTURE0);
  for (auto p : {mesh, sky, shadow, reflection}) {
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "foliage"), 1);
    glUniform1i(glGetUniformLocation(p, "grain"), 2);
    glUniform1i(glGetUniformLocation(p, "panorama"), 3);
    glUniform1i(glGetUniformLocation(p, "stone"), 4);
    glUniform1i(glGetUniformLocation(p, "meadow"), 5);
    glUniform1i(glGetUniformLocation(p, "shadowMap"), 6);
  }
}

void Renderer::Target::bind(int w, int h, int samples, bool direct) {
  if (!fbo) {
    glGenFramebuffers(1, &fbo);
    if (samples > 1 && !direct)
      glGenRenderbuffers(1, &color);
    else
      glGenTextures(1, &texture);
    glGenRenderbuffers(1, &depth);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glViewport(0, 0, w, h);
  if (width == w && height == h)
    return;
  if (samples > 1 && !direct) {
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
  } else {
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
#ifdef __ANDROID__
    if (direct)
      Context::multisampleTexture(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0,
                                  samples);
    else
#endif
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
  }
  glBindRenderbuffer(GL_RENDERBUFFER, depth);
#ifdef __ANDROID__
  if (direct)
    Context::multisampleStorage(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
  else
#endif
      if (samples > 1)
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
  else
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
  auto status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  if (status != GL_FRAMEBUFFER_COMPLETE)
    throw std::runtime_error("incomplete framebuffer: " + std::to_string(status));
  width = w;
  height = h;
}
void Renderer::Batch::upload(const World &world, bool moving) {
  if (!vao) {
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
  }
  auto data = geometry(world, moving, landscape);
  vertices = static_cast<GLsizei>(data.size());
  if (!vertices) {
    chunks.clear();
    return;
  }
  // Consecutive triangles on a ridge occupy a narrow arc. Include card widths
  // in both axes so turning the camera cannot clip a tree at a chunk boundary.
  chunks.clear();
  for (int i = 0; i < vertices;) {
    int end = i < landscape ? std::min(i + 1536, landscape) : std::min(i + 288, vertices);
    Vec lo = data[i].p, hi = lo;
    for (int k = i; k < end; k++) {
      const auto &v = data[k];
      float w = v.u < 0 ? 0 : std::abs(v.v);
      lo.x = std::min(lo.x, v.p.x - w);
      lo.y = std::min(lo.y, v.p.y);
      lo.z = std::min(lo.z, v.p.z - w);
      hi.x = std::max(hi.x, v.p.x + w);
      hi.y = std::max(hi.y, v.p.y);
      hi.z = std::max(hi.z, v.p.z + w);
    }
    chunks.push_back({(hi + lo) * .5f, (hi - lo) * .5f, i, end - i});
    i = end;
  }
  glBindVertexArray(vao);
  glBindBuffer(GL_ARRAY_BUFFER, vbo);
  glBufferData(GL_ARRAY_BUFFER, vertices * sizeof(Vertex), data.data(),
               moving ? GL_STREAM_DRAW : GL_STATIC_DRAW);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        reinterpret_cast<void *>(offsetof(Vertex, color)));
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        reinterpret_cast<void *>(offsetof(Vertex, u)));
}
void Renderer::Batch::cast() const {
  if (vertices <= landscape)
    return;
  glBindVertexArray(vao);
  glDrawArrays(GL_TRIANGLES, landscape, vertices - landscape);
}
bool inView(const World &world, Vec center, Vec extent, float aspect, float focal, float flip,
            float &depth) {
  auto b = world.basis();
  // The mirror flips world Y before the eye offset. Both views use the same shifted horizon.
  Vec p{center.x - world.camera.x, flip * center.y - world.camera.y, center.z - world.camera.z};
  auto along = [&](Vec n) { return p.x * n.x + p.y * n.y + p.z * n.z; };
  auto reach = [&](Vec n) {
    return extent.x * std::abs(n.x) + extent.y * std::abs(n.y) + extent.z * std::abs(n.z);
  };
  depth = along(b.forward);
  float farthest = depth + reach(b.forward);
  if (farthest <= 0 || std::abs(along(b.right)) - reach(b.right) > farthest * aspect / focal)
    return false;
  float y = along(b.up), height = reach(b.up);
  return !(y - height > .84f * farthest / focal || y + height < -1.16f * farthest / focal);
}
int Renderer::Batch::draw(const World &world, float aspect, float focal, float flip) {
  glBindVertexArray(vao);
  visible.clear();
  int total = 0;
  for (const auto &chunk : chunks) {
    float distance;
    if (!inView(world, chunk.center, chunk.extent, aspect, focal, flip, distance))
      continue;
    int depth = int(distance / 5);
    visible.push_back({depth, chunk.first, chunk.count});
    total += chunk.count;
  }
  // Coarse depth bins keep nearby occluders first without splitting every contiguous run.
  std::sort(visible.begin(), visible.end(), [](const Draw &a, const Draw &b) {
    return a.depth != b.depth ? a.depth < b.depth : a.first < b.first;
  });
  int first = 0, count = 0;
  for (const auto &item : visible) {
    if (count && item.first != first + count) {
      glDrawArrays(GL_TRIANGLES, first, count);
      count = 0;
    }
    if (!count)
      first = item.first;
    count += item.count;
  }
  if (count)
    glDrawArrays(GL_TRIANGLES, first, count);
  return total / 3;
}
void Renderer::frame(const World &world, int w, int h, double seconds, bool moved) {
  clock = seconds >= 0 ? seconds : world.tick / 60.0;
  // Anchor the shadow map to the same grid from any camera path.
  Vec origin{4 * std::round(world.camera.x / 4), 0, 4 * std::round(world.camera.z / 4)};
  bool updateShadow = lastTick < 0 || origin.x != shadowEye.x || origin.z != shadowEye.z ||
                      world.sun != shadowSun || world.daylight != shadowDaylight;
  if (lastTick < 0) {
    syncModels(world);
    if (!models.empty() && !modelProgram) {
      modelShadow = program(shaders::model, shaders::modelDepth);
      modelProgram = program(shaders::model, shaders::modelSurface);
      for (auto p : {modelProgram, modelShadow}) {
        glUseProgram(p);
        glUniform1i(glGetUniformLocation(p, "shadowMap"), 6);
        glUniform1i(glGetUniformLocation(p, "albedo"), 7);
        glUniform1i(glGetUniformLocation(p, "normalMap"), 8);
        glUniform1i(glGetUniformLocation(p, "metalRough"), 9);
        glUniform1i(glGetUniformLocation(p, "coverage"), samples > 1);
        glUniform1i(glGetUniformLocation(p, "palette"), 10);
      }
    }
    scenery.upload(world, false);
  }
  if (lastTick < 0 || (actors.vertices && (lastTick != world.tick || moved)))
    actors.upload(world, true);
  checkGL("upload");
  updateShadow |= (actors.vertices > 0 || movingModels) && (lastTick != world.tick || moved);
  float aspect = float(w) / h;
  bool updateMirror = updateShadow || mirror.width != w / 2 || mirror.height != h / 2 ||
                      reflectedYaw != world.yaw || reflectedPitch != world.pitch ||
                      reflectedRoll != world.roll || reflectedFov != world.fov ||
                      reflectedAspect != aspect || reflectedEye.x != world.camera.x ||
                      reflectedEye.y != world.camera.y || reflectedEye.z != world.camera.z;
  float angle = world.yaw * .017453293f;
  float focal = 1.f / std::tan(world.fov * .008726646f);
  if (!particleProgram)
    particleProgram = program(shaders::particle, shaders::particleSurface);
  for (auto p : {mesh, sky, shadow, reflection, modelProgram, modelShadow, particleProgram}) {
    if (!p || ((p == modelProgram || p == modelShadow) && models.empty()) ||
        ((p == shadow || p == modelShadow) && !updateShadow) || (p == reflection && !updateMirror))
      continue;
    glUseProgram(p);
    glUniform1f(glGetUniformLocation(p, "aspect"), aspect);
    glUniform1f(glGetUniformLocation(p, "focal"), focal);
    glUniform2f(glGetUniformLocation(p, "shadowOrigin"), origin.x, origin.z);
    glUniform1f(glGetUniformLocation(p, "sun"), world.sun);
    glUniform1f(glGetUniformLocation(p, "daylight"), world.daylight);
    glUniform3f(glGetUniformLocation(p, "eye"), world.camera.x, world.camera.y, world.camera.z);
    glUniform2f(glGetUniformLocation(p, "rotation"), std::cos(angle), std::sin(angle));
    glUniform1f(glGetUniformLocation(p, "murk"), world.weather.fog);
    glUniform1f(glGetUniformLocation(p, "waves"), world.weather.waves);
    auto axes = world.basis();
    glUniform3f(glGetUniformLocation(p, "camRight"), axes.right.x, axes.right.y, axes.right.z);
    glUniform3f(glGetUniformLocation(p, "camUp"), axes.up.x, axes.up.y, axes.up.z);
    glUniform3f(glGetUniformLocation(p, "camForward"), axes.forward.x, axes.forward.y,
                axes.forward.z);
  }
  if (updateShadow) {
    glUseProgram(shadow);
    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo);
    glViewport(0, 0, shadowSize, shadowSize);
    glEnable(GL_DEPTH_TEST);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.5f, 2.f);
    scenery.cast();
    actors.cast();
    drawModels(world, aspect, focal, 0);
    glDisable(GL_POLYGON_OFFSET_FILL);
    checkGL("shadow");
    shadowEye = origin;
    shadowSun = world.sun;
    shadowDaylight = world.daylight;
  }
  auto draw = [&](GLuint p, float flip) {
    glUseProgram(p);
    glEnable(GL_DEPTH_TEST);
    glUniform1f(glGetUniformLocation(p, "mirror"), flip);
    visibleTriangles = actors.draw(world, aspect, focal, flip);
    visibleTriangles += scenery.draw(world, aspect, focal, flip);
    visibleTriangles += drawModels(world, aspect, focal, flip);
  };
  if (updateMirror) {
    mirror.bind(w / 2, h / 2);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    draw(reflection, -1);
    drawParticles(world, aspect, focal, -1);
    checkGL("reflection");
    reflectedEye = world.camera;
    reflectedYaw = world.yaw;
    reflectedPitch = world.pitch;
    reflectedRoll = world.roll;
    reflectedFov = world.fov;
    reflectedAspect = aspect;
#ifdef __ANDROID__
    const GLenum depth = GL_DEPTH_ATTACHMENT;
    Context::invalidate(GL_FRAMEBUFFER, 1, &depth);
#endif
  }
  image.bind(w, h, direct ? samples : 1, direct);
  checkGL("image target");
  if (samples > 1 && !direct)
    multisample.bind(w, h, samples);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  glClearColor(0, 0, 0, 0);
  if (samples > 1)
    glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
  draw(mesh, 1);
  glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
  if (samples > 1)
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
  glDepthFunc(GL_LEQUAL);
  glUseProgram(sky);
  syncSky(world);
  glUniform1f(glGetUniformLocation(sky, "time"), float(clock));
  glBindTexture(GL_TEXTURE_2D, mirror.texture);
  glBindVertexArray(scenery.vao);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glDepthFunc(GL_LESS);
  drawParticles(world, aspect, focal, 1);
#ifdef __ANDROID__
  const GLenum depth = GL_DEPTH_ATTACHMENT;
  Context::invalidate(GL_FRAMEBUFFER, 1, &depth);
  // End the render pass even if a cached mirror lets the next frame skip FBO switches.
  if (direct)
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
#endif
  if (samples > 1 && !direct) {
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, image.fbo);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, image.fbo);
  }
  post(world, w, h);
  checkGL("frame");
  lastTick = world.tick;
}
std::string base64(const std::vector<unsigned char> &bytes) {
  static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((bytes.size() + 2) / 3 * 4);
  for (size_t i = 0; i < bytes.size(); i += 3) {
    unsigned n = bytes[i] << 16 | (i + 1 < bytes.size() ? bytes[i + 1] << 8 : 0) |
                 (i + 2 < bytes.size() ? bytes[i + 2] : 0);
    out += digits[n >> 18 & 63];
    out += digits[n >> 12 & 63];
    out += i + 1 < bytes.size() ? digits[n >> 6 & 63] : '=';
    out += i + 2 < bytes.size() ? digits[n & 63] : '=';
  }
  return out;
}
int Renderer::drawParticles(const World &world, float aspect, float focal, float flip) {
  static std::vector<Particle> list;
  particles(world, clock, list);
  if (list.empty())
    return 0;
  if (list.size() > 200000)
    list.resize(200000);
  // Back to front along the view, for correct blending.
  auto axes = world.basis();
  auto depth = [&](const Particle &p) {
    Vec d{p.position.x - world.camera.x, p.position.y * flip - world.camera.y,
          p.position.z - world.camera.z};
    return d.x * axes.forward.x + d.y * axes.forward.y + d.z * axes.forward.z;
  };
  std::sort(list.begin(), list.end(),
            [&](const Particle &a, const Particle &b) { return depth(a) > depth(b); });
  particleData.clear();
  for (const auto &p : list)
    particleData.insert(particleData.end(), {p.position.x, p.position.y, p.position.z, p.size, p.r,
                                             p.g, p.b, p.a, p.stretch, p.glow});
  if (!particleVao) {
    glGenVertexArrays(1, &particleVao);
    glGenBuffers(1, &particleBuffer);
    glBindVertexArray(particleVao);
    glBindBuffer(GL_ARRAY_BUFFER, particleBuffer);
    const int sizes[] = {4, 4, 2}, offsets[] = {0, 4, 8};
    for (GLuint slot = 0; slot < 3; slot++) {
      glEnableVertexAttribArray(slot);
      glVertexAttribPointer(slot, sizes[slot], GL_FLOAT, GL_FALSE, 10 * sizeof(float),
                            reinterpret_cast<const void *>(size_t(offsets[slot]) * sizeof(float)));
      glVertexAttribDivisor(slot, 1);
    }
  }
  glBindVertexArray(particleVao);
  glBindBuffer(GL_ARRAY_BUFFER, particleBuffer);
  glBufferData(GL_ARRAY_BUFFER, particleData.size() * sizeof(float), particleData.data(),
               GL_STREAM_DRAW);
  glUseProgram(particleProgram);
  glUniform1f(glGetUniformLocation(particleProgram, "aspect"), aspect);
  glUniform1f(glGetUniformLocation(particleProgram, "mirror"), flip);
  glUniform1f(glGetUniformLocation(particleProgram, "focal"), focal);
  glEnable(GL_DEPTH_TEST);
  glDepthMask(GL_FALSE);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, GLsizei(list.size()));
  glDisable(GL_BLEND);
  glDepthMask(GL_TRUE);
  return int(list.size());
}
std::vector<unsigned char> encodePng(int w, int h, const unsigned char *rgba, bool bottomUp) {
  stbi_flip_vertically_on_write(bottomUp);
  std::vector<unsigned char> png;
  stbi_write_png_to_func(
      [](void *context, void *bytes, int size) {
        auto out = static_cast<std::vector<unsigned char> *>(context);
        out->insert(out->end(), static_cast<unsigned char *>(bytes),
                    static_cast<unsigned char *>(bytes) + size);
      },
      &png, w, h, 4, rgba, w * 4);
  stbi_flip_vertically_on_write(0);
  if (png.empty())
    throw std::runtime_error("PNG encoding failed");
  return png;
}
void Renderer::post(const World &world, int w, int h) {
  shown = image.fbo;
  const auto &g = world.grade;
  if (!g.active())
    return;
  if (!gradeProgram) {
    gradeProgram = program(shaders::fullscreen, shaders::grade);
    bloomProgram = program(shaders::fullscreen, shaders::bloomPrep);
    blurProgram = program(shaders::fullscreen, shaders::blur);
    glGenVertexArrays(1, &postVao);
  }
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_BLEND);
  glBindVertexArray(postVao);
  glActiveTexture(GL_TEXTURE12);
  glBindTexture(GL_TEXTURE_2D, image.texture);
  float bloom = g["bloom"];
  if (bloom > 0) {
    int bw = std::max(1, w / 2), bh = std::max(1, h / 2);
    bloomA.bind(bw, bh);
    glUseProgram(bloomProgram);
    glUniform1i(glGetUniformLocation(bloomProgram, "gSource"), 12);
    glUniform2f(glGetUniformLocation(bloomProgram, "gTexel"), 1.f / float(w), 1.f / float(h));
    glUniform1f(glGetUniformLocation(bloomProgram, "gThreshold"), g["bloom_threshold"]);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glUseProgram(blurProgram);
    glUniform1i(glGetUniformLocation(blurProgram, "gSource"), 13);
    float radius = g["bloom_radius"] * float(std::max(bw, bh)) / 640.f; // Same look at any size
    for (int pass = 0; pass < 3; pass++) {
      for (int axis = 0; axis < 2; axis++) {
        (axis ? bloomA : bloomB).bind(bw, bh);
        glActiveTexture(GL_TEXTURE13);
        glBindTexture(GL_TEXTURE_2D, (axis ? bloomB : bloomA).texture);
        glUniform2f(glGetUniformLocation(blurProgram, "gStep"), axis ? 0 : radius / float(bw),
                    axis ? radius / float(bh) : 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
      }
      radius *= 1.8f;
    }
    glActiveTexture(GL_TEXTURE13);
    glBindTexture(GL_TEXTURE_2D, bloomA.texture);
  }
  if (g.lut != lutImage) {
    lutImage = g.lut;
    if (lutImage) {
      if (!lutTexture)
        glGenTextures(1, &lutTexture);
      glActiveTexture(GL_TEXTURE14);
      glBindTexture(GL_TEXTURE_3D, lutTexture);
      glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      for (auto wrap : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R})
        glTexParameteri(GL_TEXTURE_3D, wrap, GL_CLAMP_TO_EDGE);
      glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
      int n = lutImage->size;
      glTexImage3D(GL_TEXTURE_3D, 0, GL_RGB16F, n, n, n, 0, GL_RGB, GL_FLOAT, lutImage->rgb.data());
    }
  }
  glActiveTexture(GL_TEXTURE14);
  glBindTexture(GL_TEXTURE_3D, lutImage ? lutTexture : 0);
  graded.bind(w, h);
  auto p = gradeProgram;
  glUseProgram(p);
  auto set = [&](const char *name, float value) {
    glUniform1f(glGetUniformLocation(p, name), value);
  };
  glUniform1i(glGetUniformLocation(p, "gFrame"), 12);
  glUniform1i(glGetUniformLocation(p, "gBloom"), 13);
  glUniform1i(glGetUniformLocation(p, "gLut"), 14);
  glUniform2f(glGetUniformLocation(p, "gTexel"), 1.f / float(w), 1.f / float(h));
  set("gAspect", float(w) / float(h));
  set("gSeed", float(std::fmod(clock * 60, 997.0)));
  for (auto [uniform, field] : {std::pair{"gExposure", "exposure"},
                                {"gBrightness", "brightness"},
                                {"gContrast", "contrast"},
                                {"gSaturation", "saturation"},
                                {"gVibrance", "vibrance"},
                                {"gGamma", "gamma"},
                                {"gTemperature", "temperature"},
                                {"gTint", "tint"},
                                {"gShadows", "shadows"},
                                {"gHighlights", "highlights"},
                                {"gFade", "fade"},
                                {"gVignette", "vignette"},
                                {"gGrain", "grain"},
                                {"gSharpen", "sharpen"},
                                {"gChromatic", "chromatic"},
                                {"gLutStrength", "lut_strength"}})
    set(uniform, g[field]);
  set("gBloomAmount", bloom);
  set("gRolloff", std::clamp(std::max(g["exposure"], 0.f) + bloom +
                                 std::max(g["contrast"] - 1, 0.f) + std::max(g["highlights"], 0.f),
                             0.f, 1.f));
  glUniform3f(glGetUniformLocation(p, "gShadowTint"), g.shadowTint.x, g.shadowTint.y,
              g.shadowTint.z);
  glUniform3f(glGetUniformLocation(p, "gHighlightTint"), g.highlightTint.x, g.highlightTint.y,
              g.highlightTint.z);
  glUniform1i(glGetUniformLocation(p, "gUseLut"), lutImage != nullptr);
  if (lutImage) {
    auto low = lutImage->low, range = lutImage->high - lutImage->low;
    float n = float(lutImage->size);
    glUniform3f(glGetUniformLocation(p, "gLutLow"), low.x, low.y, low.z);
    glUniform3f(glGetUniformLocation(p, "gLutRange"), range.x, range.y, range.z);
    glUniform2f(glGetUniformLocation(p, "gLutMap"), (n - 1) / n, .5f / n);
  }
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glActiveTexture(GL_TEXTURE0);
  glEnable(GL_DEPTH_TEST);
  shown = graded.fbo;
}
void Renderer::syncSky(const World &world) {
  if (world.panorama != skyImage) {
    skyImage = world.panorama;
    if (skyImage) {
      if (!skyTexture)
        glGenTextures(1, &skyTexture);
      glActiveTexture(GL_TEXTURE11);
      glBindTexture(GL_TEXTURE_2D, skyTexture);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, skyImage->width, skyImage->height, 0, GL_RGB,
                   GL_FLOAT, skyImage->rgb.data());
      glActiveTexture(GL_TEXTURE0);
    }
  }
  glUniform1i(glGetUniformLocation(sky, "hdri"), skyImage != nullptr);
  glUniform1i(glGetUniformLocation(sky, "skyMap"), 11);
  glUniform2f(glGetUniformLocation(sky, "skyParams"), world.skyRotation / 360.f,
              std::exp2(world.skyExposure));
}
void Renderer::still(const World &world, int w, int h, double seconds, bool moved,
                     std::vector<unsigned char> &rgba) {
  frame(world, w, h, seconds, moved);
  rgba.resize(size_t(w) * size_t(h) * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, shown);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
  if (glGetError() != GL_NO_ERROR)
    throw std::runtime_error("readback failed");
}
int Renderer::maxSize() const {
  GLint texture = 0, renderbuffer = 0, viewport[2] = {};
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &texture);
  glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &renderbuffer);
  glGetIntegerv(GL_MAX_VIEWPORT_DIMS, viewport);
  return std::min({texture, renderbuffer, viewport[0], viewport[1]});
}
const char *Renderer::gpu() const {
  return reinterpret_cast<const char *>(glGetString(GL_RENDERER));
}
Json Renderer::capture(const World &world, int w, int h, const std::string &file, int repetitions,
                       bool sweep, bool encode, const std::function<void(World &, int)> &advance) {
  bool still = !file.empty() || encode; // A still image, not a benchmark
  using clock = std::chrono::steady_clock;
  auto simulated = world;
  frame(world, w, h);
  glFinish();
  checkGL("warm-up");
  auto start = clock::now();
  for (int i = 0; i < repetitions; i++) {
    if (!still) {
      if (advance)
        advance(simulated, 1);
      else
        simulated.step(1);
    }
    if (sweep) {
      float travel = std::sin(6.2831853f * (i + 1) / repetitions);
      simulated.yaw = world.yaw + 12 * travel;
      simulated.camera.x = world.camera.x + 2.5f * travel;
    }
    frame(simulated, w, h);
    // Limit outstanding offscreen work on drivers without a swapchain throttle.
    if ((i + 1) % 8 == 0)
      glFinish();
  }
  glFinish();
  checkGL("benchmark");
  double ms = std::chrono::duration<double, std::milli>(clock::now() - start).count() / repetitions;
  Json stats = {{"gpu", reinterpret_cast<const char *>(glGetString(GL_RENDERER))},
                {"width", w},
                {"height", h},
                {"samples", samples},
                {"triangles", (scenery.vertices + actors.vertices) / 3 + modelTriangles},
                {"unique_models", models.size()},
                {"visible_instances", modelInstances},
                {"model_draws", modelDraws},
                {"submitted_triangles", visibleTriangles},
                {"frames", repetitions},
                {"mean_ms", ms}};
  if (!still)
    stats["sweep"] = sweep;
  if (still) {
    std::vector<unsigned char> data(w * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, shown);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, data.data());
    if (glGetError() != GL_NO_ERROR)
      throw std::runtime_error("readback failed");
    auto png = encodePng(w, h, data.data(), true);
    if (!file.empty()) {
      replaceFile(file, [&](const std::filesystem::path &path) {
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char *>(png.data()), std::streamsize(png.size()));
        out.close();
        return bool(out);
      });
      stats["file"] = file;
    }
    if (encode)
      stats["png"] = base64(png);
  }
  return stats;
}
#ifndef __ANDROID__
void Renderer::play(World &world, const std::function<void(World &, int)> &advance) {
  auto *window = context.window;
  auto down = [&](int k) { return glfwGetKey(window, k) == GLFW_PRESS; };
  double prev = glfwGetTime(), left = 0;
  // With controls, the scene's bindings read the keyboard, mouse and first gamepad; the mouse
  // is captured for looking. Without, arrows turn and WASD moves a free camera.
  bool controlled = world.controls.active();
  bool looking =
      controlled && world.controls.scheme != "none" && world.controls.scheme != "top_down";
  if (looking) {
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    if (glfwRawMouseMotionSupported())
      glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
  }
  double mouseX = 0, mouseY = 0;
  glfwGetCursorPos(window, &mouseX, &mouseY);
  while (!glfwWindowShouldClose(window) && !down(GLFW_KEY_ESCAPE)) {
    glfwPollEvents();
    double now = glfwGetTime();
    float dt = float(std::min(.1, now - prev));
    prev = now;
    if (controlled) {
      double x, y;
      glfwGetCursorPos(window, &x, &y);
      float dx = float(x - mouseX), dy = float(y - mouseY);
      mouseX = x, mouseY = y;
      GLFWgamepadstate pad{};
      bool hasPad =
          glfwJoystickIsGamepad(GLFW_JOYSTICK_1) && glfwGetGamepadState(GLFW_JOYSTICK_1, &pad);
      auto &c = world.controls;
      c.held.clear();
      for (const auto &[action, list] : c.bindings) {
        float value = 0;
        for (const auto &b : list) {
          float v = 0;
          if (b.device == 0)
            v = glfwGetKey(window, b.code) == GLFW_PRESS;
          else if (b.device == 1)
            v = glfwGetMouseButton(window, b.code) == GLFW_PRESS;
          else if (b.device == 2) { // Mouse motion looks in degrees (0.12 per pixel)
            float d = (b.code == 0 ? dx : -dy) * .12f * b.sign;
            if (action == "look_x")
              c.lookYaw += d;
            else if (action == "look_y")
              c.lookPitch += d;
            continue;
          } else if (hasPad && b.device == 3)
            v = pad.buttons[b.code] == GLFW_PRESS;
          else if (hasPad && b.device == 4)
            v = b.code >= 4 ? (pad.axes[b.code] + 1) / 2 : pad.axes[b.code]; // Triggers 0..1
          value += v * b.sign;
        }
        if (value != 0)
          c.held[action] = std::clamp(value, -1.f, 1.f);
      }
    } else {
      world.yaw =
          std::remainder(world.yaw + dt * 55 * (down(GLFW_KEY_RIGHT) - down(GLFW_KEY_LEFT)), 360.f);
      float a = world.yaw * .017453293f;
      Vec forward{std::sin(a), 0, -std::cos(a)}, right{std::cos(a), 0, std::sin(a)};
      world.camera = world.camera + forward * (dt * 7 * (down(GLFW_KEY_W) - down(GLFW_KEY_S))) +
                     right * (dt * 7 * (down(GLFW_KEY_D) - down(GLFW_KEY_A)));
    }
    left += dt * 60;
    if (left >= 1) {
      advance(world, int(left));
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
