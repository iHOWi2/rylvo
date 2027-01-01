#ifdef __ANDROID__
#include <EGL/egl.h>
#endif
#define GLAD_GL_IMPLEMENTATION
#include "context.hpp"
#include <stdexcept>
#include <string>

#ifdef __ANDROID__
#include <dlfcn.h>

namespace rylvo {
namespace {
// Use the Android driver even when Termux also has a Mesa installation.
void *library(const char *name) {
  const auto path = std::string(sizeof(void *) == 8 ? "/system/lib64/" : "/system/lib/") + name;
  void *lib = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!lib)
    throw std::runtime_error(dlerror());
  return lib;
}
template <class T> T symbol(void *lib, const char *name) {
  auto fn = reinterpret_cast<T>(dlsym(lib, name));
  if (!fn)
    throw std::runtime_error(dlerror());
  return fn;
}
#define EGL(name) symbol<decltype(&egl##name)>(egl, "egl" #name)
void *egl, *gles;
EGLDisplay display;
EGLContext context;
EGLSurface surface;
} // namespace

void (*Context::multisampleTexture)(GLenum, GLenum, GLenum, GLuint, GLint, GLsizei) = nullptr;
void (*Context::multisampleStorage)(GLenum, GLsizei, GLenum, GLsizei, GLsizei) = nullptr;
void (*Context::invalidate)(GLenum, GLsizei, const GLenum *) = nullptr;
Context::Context(bool visible) {
  if (visible)
    throw std::runtime_error("use render or serve for headless Termux");
  egl = library("libEGL.so");
  gles = library("libGLESv3.so");
  display = EGL(GetDisplay)(EGL_DEFAULT_DISPLAY);
  if (!EGL(Initialize)(display, nullptr, nullptr))
    throw std::runtime_error("eglInitialize failed");
  EGLint count = 0;
  EGLConfig config{};
  const EGLint attrs[] = {EGL_SURFACE_TYPE,
                          EGL_PBUFFER_BIT,
                          EGL_RENDERABLE_TYPE,
                          EGL_OPENGL_ES3_BIT,
                          EGL_RED_SIZE,
                          8,
                          EGL_GREEN_SIZE,
                          8,
                          EGL_BLUE_SIZE,
                          8,
                          EGL_NONE};
  if (!EGL(ChooseConfig)(display, attrs, &config, 1, &count) || !count)
    throw std::runtime_error("no EGL ES3 config");
  const EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
  const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  surface = EGL(CreatePbufferSurface)(display, config, size);
  context = EGL(CreateContext)(display, config, EGL_NO_CONTEXT, version);
  if (!context || !surface || !EGL(MakeCurrent)(display, surface, surface, context))
    throw std::runtime_error("cannot create ES3 context");
  if (!gladLoadGL(
          [](const char *name) { return reinterpret_cast<GLADapiproc>(dlsym(gles, name)); }))
    throw std::runtime_error("cannot load GLES3");
  invalidate = symbol<decltype(invalidate)>(gles, "glInvalidateFramebuffer");
  // Desktop GLAD only loads these at GL 3.3 / 3.1. Both are core in ES 3.0.
  glVertexAttribDivisor = symbol<PFNGLVERTEXATTRIBDIVISORPROC>(gles, "glVertexAttribDivisor");
  glDrawElementsInstanced = symbol<PFNGLDRAWELEMENTSINSTANCEDPROC>(gles, "glDrawElementsInstanced");
  GLint extensions = 0;
  glGetIntegerv(GL_NUM_EXTENSIONS, &extensions);
  for (int i = 0; i < extensions; i++) {
    auto name = reinterpret_cast<const char *>(glGetStringi(GL_EXTENSIONS, i));
    if (std::string(name) == "GL_EXT_multisampled_render_to_texture") {
      multisampleTexture = reinterpret_cast<decltype(multisampleTexture)>(
          EGL(GetProcAddress)("glFramebufferTexture2DMultisampleEXT"));
      multisampleStorage = reinterpret_cast<decltype(multisampleStorage)>(
          EGL(GetProcAddress)("glRenderbufferStorageMultisampleEXT"));
      break;
    }
  }
}
Context::~Context() {
  EGL(MakeCurrent)(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  EGL(DestroySurface)(display, surface);
  EGL(DestroyContext)(display, context);
  EGL(Terminate)(display);
  dlclose(gles);
  dlclose(egl);
}
} // namespace rylvo
#else
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
namespace rylvo {
Context::Context(bool visible) {
  if (!glfwInit())
    throw std::runtime_error("GLFW init failed (Linux: use X11 or xvfb-run)");
  glfwWindowHint(GLFW_VISIBLE, visible);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  window = glfwCreateWindow(1280, 720, "Rylvo", nullptr, nullptr);
  if (!window)
    throw std::runtime_error("OpenGL 3.3 unavailable");
  glfwMakeContextCurrent(window);
  if (!gladLoadGL(glfwGetProcAddress))
    throw std::runtime_error("cannot load OpenGL");
  glfwSwapInterval(1);
}
Context::~Context() {
  glfwDestroyWindow(window);
  glfwTerminate();
}
} // namespace rylvo
#endif
