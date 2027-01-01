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
#ifndef __ANDROID__
  GLFWwindow *window{};
#endif
};
} // namespace rylvo
