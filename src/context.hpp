#pragma once
#include <glad/gl.h>
struct GLFWwindow;

namespace rylvo {
class Context {
public:
  explicit Context(bool visible);
  ~Context();
  Context(const Context &) = delete;
  Context &operator=(const Context &) = delete;
#ifdef __ANDROID__
  static void (*multisampleTexture)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei);
  static void (*multisampleStorage)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
  static void (*invalidate)(GLenum, GLsizei, const GLenum *);
#else
  GLFWwindow *window{};
#endif
};
} // namespace rylvo
