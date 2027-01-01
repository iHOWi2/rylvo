#include "render.hpp"
#include "model.hpp"
#include <algorithm>

namespace rylvo {
Renderer::ModelBatch::~ModelBatch() {
  glDeleteVertexArrays(1, &vao);
  glDeleteBuffers(3, buffers);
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

void Renderer::ModelBatch::draw(GLuint p, bool depth) {
  glBindVertexArray(vao);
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
  float angle = world.yaw * .017453293f;
  float c = std::cos(angle), s = std::sin(angle);
  for (auto &[key, batch] : models)
    batch.visible.clear();
  for (auto &[id, e] : world.entities) {
    if (e.kind != "model")
      continue;
    auto &batch = models.at(e.asset);
    auto &model = *batch.model;
    auto q = e.orientation();
    // World-space box of the turned model: |R| times the half extents.
    Vec axes[3] = {q.rotate({1, 0, 0}), q.rotate({0, 1, 0}), q.rotate({0, 0, 1})};
    auto center = (model.high + model.low) * (.5f * e.scale);
    auto half = (model.high - model.low) * (.5f * e.scale);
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
      Vec offset = a - world.camera;
      float d = offset.x * s - offset.z * c, x = offset.x * c + offset.z * s;
      float farthest = d + std::abs(s) * r.x + std::abs(c) * r.z, y = a.y * flip - world.camera.y;
      float lateral = std::abs(c) * r.x + std::abs(s) * r.z;
      if (farthest <= 0 || std::abs(x) > farthest * aspect / focal + lateral ||
          y - r.y > .84f * farthest / focal || y + r.y < -1.16f * farthest / focal)
        continue;
    }
    batch.visible.push_back({e.position, e.scale, e.color, q});
  }
  int triangles = 0;
  for (auto &[key, batch] : models) {
    if (batch.visible.empty())
      continue;
    batch.draw(p, depth);
    modelInstances += int(batch.visible.size());
    modelDraws += int(batch.model->parts.size());
    triangles += int(batch.model->indices.size() / 3 * batch.visible.size());
  }
  return triangles;
}
} // namespace rylvo
