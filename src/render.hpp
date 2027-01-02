#pragma once
#include "world.hpp"
#include "context.hpp"
#include "model.hpp"
#include "material.hpp"
#include "hud.hpp"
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
  struct ModelBatch {
    std::shared_ptr<const Model> model;
    GLuint vao{}, buffers[3]{};
    std::vector<GLuint> textures;
    struct Instance {
      Vec position;
      float scale;
      Vec color;
      Quat rotation;
    };
    std::vector<Instance> visible;
    std::vector<const std::vector<Mat4> *> poses; // Joint palettes of visible skinned instances
    GLuint joints{};
    ~ModelBatch();
    void upload(std::shared_ptr<const Model> data);
    void draw(GLuint program, bool depth, GLuint palette);
  };
  std::map<std::string, ModelBatch> models;
  GLuint modelProgram{}, modelShadow{}, paletteTexture{}, particleProgram{}, particleVao{},
      particleBuffer{};
  std::vector<float> particleData;
  int drawParticles(const World &world, float aspect, float focal, float flip);
  double clock =
      0; // Seconds of the frame being drawn, for skinned models (double: exact at late ticks)
  // Joint palette per entity, valid for one model object, clip playback and time.
  struct Pose {
    const Model *model = nullptr;
    std::vector<ClipPlayback> clips;
    double clock = -1;
    std::vector<Mat4> palette;
  };
  std::map<std::string, Pose> poseCache;
  bool movingModels{};
  std::shared_ptr<const Panorama> skyImage; // HDRI currently in skyTexture (unit 11)
  GLuint skyTexture{};
  // Post-processing (colour grade, bloom, lens effects); shown is the framebuffer that holds
  // the finished frame.
  Target graded, bloomA, bloomB;
  GLuint gradeProgram{}, bloomProgram{}, blurProgram{}, postVao{}, lutTexture{}, shown{};
  std::shared_ptr<const Lut> lutImage;
  void post(const World &world, int w, int h);
  // HUD overlay (after grading, so it is never graded)
  GLuint hudProgram{}, hudVao{}, hudVbo{};
  std::map<const Font *, GLuint> fontTextures;
  std::map<const Pixels *, std::pair<std::shared_ptr<const Pixels>, GLuint>> imageTextures;
  void drawHud(const World &world, int w, int h);
  void syncSky(const World &world);
  int modelTriangles{}, modelDraws{}, modelInstances{};
  void syncModels(const World &world);
  int drawModels(const World &world, float aspect, float focal, float flip);
  GLuint mesh, sky, shadow, reflection, shadowFbo{};
  int visibleTriangles{};
  Vec shadowEye;
  Vec reflectedEye;
  float reflectedYaw{}, reflectedPitch{}, reflectedRoll{}, reflectedFov{}, reflectedAspect{},
      shadowSun{}, shadowDaylight{};
  int samples = 1;
  bool direct = false;
  int lastTick = -1;
  // seconds drives animated shaders (negative: tick / 60); moved forces moving
  // geometry and shadows to update between ticks.
  void frame(const World &world, int w, int h, double seconds = -1, bool moved = false);

public:
  bool showHud = true; // Draw the scene HUD over frames
  explicit Renderer(bool visible = false);
  // Call after any change to the world outside stepping: batches, models and poses rebuild.
  uint64_t seenRevision = 0; // World revision the uploaded batches belong to
  void invalidate() {
    lastTick = -1;
    poseCache.clear();
  }
  // advance moves a benchmark's private copy of the world (the session's own stepping,
  // so bodies run in the physics engine); stills never step.
  Json capture(const World &world, int w, int h, const std::string &file, int repetitions,
               bool sweep, bool encode = false,
               const std::function<void(World &, int)> &advance = nullptr);
  // Renders one video frame and reads it back as RGBA rows, bottom row first.
  void still(const World &world, int w, int h, double seconds, bool moved,
             std::vector<unsigned char> &rgba);
  // Largest frame edge the GPU can render to.
  int maxSize() const;
  const char *gpu() const;
#ifndef __ANDROID__
  void play(World &world, const std::function<void(World &, int)> &advance);
#endif
  // Draws a frame and copies it to the window's framebuffer (0) at w x h.
  void present(const World &world, int w, int h);
  Context &gl() { return context; }
};
// Conservative view test for a box (flip mirrors it across the water). Returns false when
// the box is surely off screen; depth is the distance of its centre along the view.
bool inView(const World &world, Vec center, Vec extent, float aspect, float focal, float flip,
            float &depth);
// PNG bytes of RGBA rows; bottomUp flips them.
std::vector<unsigned char> encodePng(int w, int h, const unsigned char *rgba, bool bottomUp);
std::string base64(const std::vector<unsigned char> &bytes);
} // namespace rylvo
