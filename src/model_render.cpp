#include "render.hpp"
#include "model.hpp"
#include <algorithm>

namespace rylvo {
Renderer::ModelBatch::~ModelBatch() {
  glDeleteVertexArrays(1, &vao);
  glDeleteBuffers(3, buffers);
  if (joints)
    glDeleteBuffers(1, &joints);
  glDeleteTextures(GLsizei(textures.size()), textures.data());
}

void Renderer::ModelBatch::upload(std::shared_ptr<const Model> data) {
  model = std::move(data);
  glGenVertexArrays(1, &vao);
  glBindVertexArray(vao);
  glGenBuffers(3, buffers);
  glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
  glBufferData(GL_ARRAY_BUFFER, model->vertices.size() * sizeof(Model::Vertex),
               model->vertices.data(), GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffers[1]);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, model->indices.size() * sizeof(uint32_t),
               model->indices.data(), GL_STATIC_DRAW);
  if (model->skinned()) {
    // Skinned models draw their bind pose; joints and weights ride in a second buffer.
    glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
    glBufferData(GL_ARRAY_BUFFER, model->bind.size() * sizeof(Model::Vertex), model->bind.data(),
                 GL_STATIC_DRAW);
    std::vector<float> weights;
    weights.reserve(model->bind.size() * 8);
    for (size_t i = 0; i < model->bind.size(); ++i) {
      weights.insert(weights.end(), model->jointIndex[i].begin(), model->jointIndex[i].end());
      weights.insert(weights.end(), model->jointWeight[i].begin(), model->jointWeight[i].end());
    }
    glGenBuffers(1, &joints);
    glBindBuffer(GL_ARRAY_BUFFER, joints);
    glBufferData(GL_ARRAY_BUFFER, weights.size() * sizeof(float), weights.data(), GL_STATIC_DRAW);
    for (GLuint slot : {6u, 7u}) {
      glEnableVertexAttribArray(slot);
      glVertexAttribPointer(slot, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float),
                            reinterpret_cast<const void *>(size_t(slot - 6) * 4 * sizeof(float)));
    }
    glBindBuffer(GL_ARRAY_BUFFER, buffers[0]);
  }
  auto attribute = [](GLuint slot, int count, size_t offset) {
    glEnableVertexAttribArray(slot);
    glVertexAttribPointer(slot, count, GL_FLOAT, GL_FALSE,
                          slot < 3 ? sizeof(Model::Vertex) : sizeof(Instance),
                          reinterpret_cast<const void *>(offset));
    if (slot >= 3)
      glVertexAttribDivisor(slot, 1);
  };
  attribute(0, 3, offsetof(Model::Vertex, position));
  attribute(1, 3, offsetof(Model::Vertex, normal));
  attribute(2, 2, offsetof(Model::Vertex, u));
  glBindBuffer(GL_ARRAY_BUFFER, buffers[2]);
  attribute(3, 4, offsetof(Instance, position));
  attribute(4, 3, offsetof(Instance, color));
  attribute(5, 4, offsetof(Instance, rotation));
  textures.resize(model->images.size());
  glGenTextures(GLsizei(textures.size()), textures.data());
  glActiveTexture(GL_TEXTURE7);
  for (size_t i = 0; i < textures.size(); ++i) {
    auto &image = model->images[i];
    glBindTexture(GL_TEXTURE_2D, textures[i]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width, image.height, 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, image.bytes.data());
    glGenerateMipmap(GL_TEXTURE_2D);
  }
  glActiveTexture(GL_TEXTURE0);
}

void Renderer::syncModels(const World &world) {
  std::erase_if(models, [&](const auto &entry) {
    auto it = world.models.find(entry.first);
    return it == world.models.end() || it->second != entry.second.model;
  });
  for (auto &[key, model] : world.models)
    if (!models.contains(key))
      models[key].upload(model);
  modelTriangles = 0;
  movingModels = false;
  for (auto &[id, e] : world.entities) {
    if (e.kind != "model")
      continue;
    modelTriangles += int(models.at(e.asset).model->indices.size() / 3);
    movingModels |= e.moving();
  }
}

void Renderer::ModelBatch::draw(GLuint p, bool depth, GLuint palette) {
  glBindVertexArray(vao);
  if (model->skinned() && palette) { // palette 0: one instance whose pose is already bound
    // Each skinned instance has its own pose: one draw per instance with its palette.
    auto all = std::move(visible);
    auto poses = std::move(this->poses);
    glUniform1i(glGetUniformLocation(p, "skinned"), 1);
    glActiveTexture(GL_TEXTURE10);
    glBindTexture(GL_TEXTURE_2D, palette);
    for (size_t i = 0; i < all.size(); ++i) {
      glActiveTexture(GL_TEXTURE10);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 4, GLsizei(poses[i]->size()), 0, GL_RGBA, GL_FLOAT,
                   poses[i]->data());
      visible = {all[i]};
      draw(p, depth, 0);
    }
    glUniform1i(glGetUniformLocation(p, "skinned"), 0);
    visible = std::move(all);
    this->poses = std::move(poses);
    return;
  }
  glBindBuffer(GL_ARRAY_BUFFER, buffers[2]);
  glBufferData(GL_ARRAY_BUFFER, visible.size() * sizeof(Instance), visible.data(), GL_STREAM_DRAW);
  auto bind = [&](int slot, int image) {
    if (image < 0)
      return;
    glActiveTexture(GL_TEXTURE0 + slot);
    glBindTexture(GL_TEXTURE_2D, textures[image]);
  };
  auto base = glGetUniformLocation(p, "base");
  auto maps = glGetUniformLocation(p, "maps");
  auto material = glGetUniformLocation(p, "material");
  for (const auto &part : model->parts) {
    if (!depth || part.cutoff >= 0)
      bind(7, part.albedo);
    if (!depth) {
      bind(8, part.normal);
      bind(9, part.metalRough);
    }
    glUniform4f(base, part.color.x, part.color.y, part.color.z, part.opacity);
    glUniform3i(maps, part.albedo >= 0, part.normal >= 0, part.metalRough >= 0);
    glUniform4f(material, part.roughness, part.metallic, part.strength, part.cutoff);
    glDrawElementsInstanced(GL_TRIANGLES, part.count, GL_UNSIGNED_INT,
                            reinterpret_cast<const void *>(size_t(part.first) * sizeof(uint32_t)),
                            GLsizei(visible.size()));
  }
  glActiveTexture(GL_TEXTURE0);
}

int Renderer::drawModels(const World &world, float aspect, float focal, float flip) {
  modelDraws = modelInstances = 0;
  if (models.empty())
    return 0;
  bool depth = flip == 0;
  GLuint p = depth ? modelShadow : modelProgram;
  glUseProgram(p);
  glUniform1f(glGetUniformLocation(p, "mirror"), flip);
  for (auto &[key, batch] : models) {
    batch.visible.clear();
    batch.poses.clear();
  }
  if (!paletteTexture) {
    glGenTextures(1, &paletteTexture);
    glActiveTexture(GL_TEXTURE10);
    glBindTexture(GL_TEXTURE_2D, paletteTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE0);
  }
  for (auto &[id, e] : world.entities) {
    if (e.kind != "model")
      continue;
    auto &batch = models.at(e.asset);
    auto &model = *batch.model;
    auto q = e.orientation();
    // World-space box of the turned model: |R| times the half extents.
    Vec axes[3] = {q.rotate({1, 0, 0}), q.rotate({0, 1, 0}), q.rotate({0, 0, 1})};
    // Skinned models are culled by the box of their current pose, not the rest pose.
    const std::vector<Mat4> *pose = nullptr;
    Vec low = model.low, high = model.high;
    if (model.skinned()) {
      auto &cached = poseCache[id];
      if (cached.palette.empty() || cached.model != &model || cached.clock != clock ||
          cached.clips != e.clips) {
        model.palette(model.layers(e.clips, clock), cached.palette);
        cached.model = &model;
        cached.clips = e.clips;
        cached.clock = clock;
      }
      pose = &cached.palette;
      model.posedBounds(*pose, low, high);
    }
    auto center = (high + low) * (.5f * e.scale);
    auto half = (high - low) * (.5f * e.scale);
    Vec a = e.position + q.rotate(center);
    Vec r{
        std::abs(axes[0].x) * half.x + std::abs(axes[1].x) * half.y + std::abs(axes[2].x) * half.z,
        std::abs(axes[0].y) * half.x + std::abs(axes[1].y) * half.y + std::abs(axes[2].y) * half.z,
        std::abs(axes[0].z) * half.x + std::abs(axes[1].z) * half.y + std::abs(axes[2].z) * half.z};
    if (depth) {
      // Project the whole box into the same 84-unit square as lightSpace().
      float slope = 2.65f - 1.71f * world.daylight;
      float dx = a.x - 4 * std::round(world.camera.x / 4) - world.sun * slope * a.y;
      float dz = a.z - 4 * std::round(world.camera.z / 4) + slope * a.y;
      if (std::abs(dx) > 42 + r.x + std::abs(world.sun) * slope * r.y ||
          std::abs(dz) > 42 + r.z + slope * r.y)
        continue;
    } else {
      float distance;
      if (!inView(world, a, r, aspect, focal, flip, distance))
        continue;
    }
    batch.visible.push_back({e.position, e.scale, e.color, q});
    if (pose)
      batch.poses.push_back(pose);
  }
  std::erase_if(poseCache, [&](const auto &item) { return !world.entities.contains(item.first); });
  int triangles = 0;
  for (auto &[key, batch] : models) {
    if (batch.visible.empty())
      continue;
    batch.draw(p, depth, paletteTexture);
    modelInstances += int(batch.visible.size());
    // Skinned instances are drawn one by one (each has its own palette).
    modelDraws += int(batch.model->parts.size() *
                      (batch.model->skinned() ? batch.visible.size() : size_t(1)));
    triangles += int(batch.model->indices.size() / 3 * batch.visible.size());
  }
  return triangles;
}
} // namespace rylvo
