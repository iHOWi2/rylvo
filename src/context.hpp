#pragma once
#include <glad/gl.h>
struct GLFWwindow;
struct ANativeWindow;

namespace rylvo {
class Context {
public:
  explicit Context(bool visible);
  ~Context();
  Context(const Context &) = delete;
  Context &operator=(const Context &) = delete;
#ifdef RYLVO_ANDROID_APP
  // Android apps draw into the activity's window: attach it when it appears, detach when it
  // goes (the GL context and its textures live on, current on a small pbuffer meanwhile).
  bool attach(ANativeWindow *window);
  void detach();
  bool present(); // Shows the frame drawn into framebuffer 0
  int width() const;
  int height() const;
#endif
#ifdef __ANDROID__
  static void (*multisampleTexture)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei);
  static void (*multisampleStorage)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
  static void (*invalidate)(GLenum, GLsizei, const GLenum *);
#else
  GLFWwindow *window{};
#endif
};
} // namespace rylvo
