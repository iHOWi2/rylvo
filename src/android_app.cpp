// Android game runtime: a NativeActivity that plays assets/game/scene.json from its APK.
// Touches drive the HUD's buttons and joysticks (and look around elsewhere in look schemes),
// game controllers and keyboards drive the scene's bindings, sound plays through miniaudio.
#include "audio.hpp"
#include "dev.hpp"
#include "hud.hpp"
#include "physics.hpp"
#include "render.hpp"
#include <android/log.h>
#include <android/native_activity.h>
#include <android/window.h>
#include <android_native_app_glue.h>
#include <chrono>
#include <fstream>
#include <jni.h>

using namespace rylvo;
namespace fs = std::filesystem;

namespace {
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "rylvo", __VA_ARGS__)

std::string assetText(AAssetManager *assets, const char *name) {
  AAsset *a = AAssetManager_open(assets, name, AASSET_MODE_BUFFER);
  if (!a)
    return {};
  std::string text(static_cast<const char *>(AAsset_getBuffer(a)), size_t(AAsset_getLength(a)));
  AAsset_close(a);
  return text;
}

// Copies assets/game/* (listed in game/files.txt) into the app's private storage once per
// build, so the engine reads ordinary files. build.txt is written last, marking it complete.
fs::path unpack(android_app *app) {
  auto *assets = app->activity->assetManager;
  fs::path root = fs::path(app->activity->internalDataPath) / "game";
  auto stamp = assetText(assets, "game/build.txt");
  std::string have;
  {
    std::ifstream in(root / "build.txt");
    std::getline(in, have, '\0');
  }
  if (!stamp.empty() && stamp == have)
    return root;
  std::error_code ignore;
  fs::remove_all(root, ignore);
  fs::create_directories(root);
  std::string list = assetText(assets, "game/files.txt");
  size_t start = 0;
  while (start < list.size()) {
    auto end = list.find('\n', start);
    auto name = list.substr(start, end == std::string::npos ? std::string::npos : end - start);
    start = end == std::string::npos ? list.size() : end + 1;
    if (name.empty())
      continue;
    AAsset *a = AAssetManager_open(assets, ("game/" + name).c_str(), AASSET_MODE_STREAMING);
    if (!a)
      throw Error("not_found", "the APK is missing game/" + name);
    fs::create_directories((root / name).parent_path());
    std::ofstream out(root / name, std::ios::binary);
    char buffer[65536];
    int read;
    while ((read = AAsset_read(a, buffer, sizeof(buffer))) > 0)
      out.write(buffer, read);
    AAsset_close(a);
    if (!out)
      throw Error("io_error", "cannot unpack " + name);
  }
  std::ofstream(root / "build.txt", std::ios::binary) << stamp;
  return root;
}

// Android key codes mapped to the GLFW codes bindings use.
int glfwKey(int32_t key) {
  if (key >= AKEYCODE_A && key <= AKEYCODE_Z)
    return 65 + (key - AKEYCODE_A);
  if (key >= AKEYCODE_0 && key <= AKEYCODE_9)
    return 48 + (key - AKEYCODE_0);
  switch (key) {
  case AKEYCODE_SPACE:
    return 32;
  case AKEYCODE_ENTER:
    return 257;
  case AKEYCODE_TAB:
    return 258;
  case AKEYCODE_DEL:
    return 259;
  case AKEYCODE_DPAD_RIGHT:
    return 262;
  case AKEYCODE_DPAD_LEFT:
    return 263;
  case AKEYCODE_DPAD_DOWN:
    return 264;
  case AKEYCODE_DPAD_UP:
    return 265;
  case AKEYCODE_SHIFT_LEFT:
    return 340;
  case AKEYCODE_CTRL_LEFT:
    return 341;
  case AKEYCODE_ALT_LEFT:
    return 342;
  case AKEYCODE_SHIFT_RIGHT:
    return 344;
  case AKEYCODE_CTRL_RIGHT:
    return 345;
  default:
    return -1;
  }
}
int padButton(int32_t key) {
  switch (key) {
  case AKEYCODE_BUTTON_A:
    return 0;
  case AKEYCODE_BUTTON_B:
    return 1;
  case AKEYCODE_BUTTON_X:
    return 2;
  case AKEYCODE_BUTTON_Y:
    return 3;
  case AKEYCODE_BUTTON_L1:
    return 4;
  case AKEYCODE_BUTTON_R1:
    return 5;
  case AKEYCODE_BUTTON_SELECT:
    return 6;
  case AKEYCODE_BUTTON_START:
    return 7;
  case AKEYCODE_BUTTON_MODE:
    return 8;
  case AKEYCODE_BUTTON_THUMBL:
    return 9;
  case AKEYCODE_BUTTON_THUMBR:
    return 10;
  default:
    return -1;
  }
}

struct Touch {
  int32_t id;
  HudTouch hit; // What the finger landed on (button, stick) or nothing (look)
  bool look;
  float x, y;
};

struct App {
  android_app *app = nullptr;
  std::unique_ptr<Renderer> renderer;
  std::unique_ptr<AudioPlayer> speakers;
  World world;
  Physics physics;
  bool focused = false, window = false, loaded = false;
  std::vector<Touch> touches;
  std::set<int> keys;
  std::map<int, bool> buttons; // Gamepad buttons by GLFW code
  float axes[6] = {0, 0, 0, 0, -1, -1};
  float lookX = 0, lookY = 0;
  std::chrono::steady_clock::time_point last;
  double left = 0;
  bool shown = false;
  DevServer dev;
  bool devOpen = false;

  void held() { // Bindings read from touches, keys and the gamepad, like the desktop viewer
    auto &c = world.controls;
    if (!c.active())
      return;
    c.held.clear();
    for (const auto &[action, list] : c.bindings) {
      float value = 0;
      for (const auto &b : list) {
        float v = 0;
        if (b.device == 0)
          v = keys.contains(b.code);
        else if (b.device == 3)
          v = buttons[b.code];
        else if (b.device == 4 && b.code < 6)
          v = b.code >= 4 ? (axes[b.code] + 1) / 2 : axes[b.code];
        value += v * b.sign;
      }
      if (value != 0)
        c.held[action] = std::clamp(value, -1.f, 1.f);
    }
    for (const auto &t : touches) {
      if (t.look)
        continue;
      if (t.hit.stick) {
        c.held[t.hit.action] = t.hit.x;
        c.held[t.hit.actionY] = t.hit.y;
      } else if (!t.hit.action.empty())
        c.held[t.hit.action] = 1;
    }
    c.lookYaw += lookX, c.lookPitch += lookY;
    lookX = lookY = 0;
  }

  int32_t input(AInputEvent *event) {
    auto type = AInputEvent_getType(event);
    auto source = AInputEvent_getSource(event);
    if (type == AINPUT_EVENT_TYPE_KEY) {
      int32_t code = AKeyEvent_getKeyCode(event);
      bool down = AKeyEvent_getAction(event) == AKEY_EVENT_ACTION_DOWN;
      if (code == AKEYCODE_BACK) {
        if (!down)
          ANativeActivity_finish(app->activity);
        return 1;
      }
      if (int b = padButton(code); b >= 0)
        buttons[b] = down;
      else if (int k = glfwKey(code); k >= 0) {
        if (down)
          keys.insert(k);
        else
          keys.erase(k);
      } else
        return 0;
      return 1;
    }
    if (type != AINPUT_EVENT_TYPE_MOTION)
      return 0;
    if ((source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
      axes[0] = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_X, 0);
      axes[1] = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_Y, 0);
      axes[2] = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_Z, 0);
      axes[3] = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_RZ, 0);
      axes[4] = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_LTRIGGER, 0) * 2 - 1;
      axes[5] = AMotionEvent_getAxisValue(event, AMOTION_EVENT_AXIS_RTRIGGER, 0) * 2 - 1;
      return 1;
    }
    if (!loaded || !renderer)
      return 1;
    int w = renderer->gl().width(), h = renderer->gl().height();
    int32_t action = AMotionEvent_getAction(event);
    int32_t kind = action & AMOTION_EVENT_ACTION_MASK;
    size_t index = size_t((action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                          AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT);
    bool looks = world.controls.active() && world.controls.scheme != "none" &&
                 world.controls.scheme != "top_down";
    float degreesPerPixel = 180.f / float(std::max(h, 1));
    if (kind == AMOTION_EVENT_ACTION_DOWN || kind == AMOTION_EVENT_ACTION_POINTER_DOWN) {
      float x = AMotionEvent_getX(event, index), y = AMotionEvent_getY(event, index);
      Touch t{AMotionEvent_getPointerId(event, index), {}, false, x, y};
      if (auto hit = touchHud(world, w, h, x, y))
        t.hit = *hit;
      else
        t.look = looks;
      touches.push_back(t);
    } else if (kind == AMOTION_EVENT_ACTION_MOVE) {
      for (size_t i = 0; i < AMotionEvent_getPointerCount(event); i++) {
        auto id = AMotionEvent_getPointerId(event, i);
        float x = AMotionEvent_getX(event, i), y = AMotionEvent_getY(event, i);
        for (auto &t : touches)
          if (t.id == id) {
            if (t.look) {
              lookX += (x - t.x) * degreesPerPixel;
              lookY -= (y - t.y) * degreesPerPixel;
            } else if (t.hit.stick) { // Deflection from the stick's centre, kept while dragging
              float dx = (x - t.hit.cx) / t.hit.radius, dy = (y - t.hit.cy) / t.hit.radius;
              float length = std::sqrt(dx * dx + dy * dy);
              if (length > 1)
                dx /= length, dy /= length;
              t.hit.x = dx, t.hit.y = -dy;
            }
            t.x = x, t.y = y;
          }
      }
    } else if (kind == AMOTION_EVENT_ACTION_UP || kind == AMOTION_EVENT_ACTION_POINTER_UP) {
      auto id = AMotionEvent_getPointerId(event, index);
      std::erase_if(touches, [&](const Touch &t) { return t.id == id; });
    } else if (kind == AMOTION_EVENT_ACTION_CANCEL)
      touches.clear();
    return 1;
  }

  void orientation() { // From the scene's game settings, through the activity (JNI)
    int value = world.game.orientation == "portrait" ? 7 : world.game.orientation == "any" ? -1 : 6;
    JNIEnv *env = nullptr;
    auto *vm = app->activity->vm;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK)
      return;
    jobject activity = app->activity->clazz;
    jclass type = env->GetObjectClass(activity);
    if (jmethodID method = env->GetMethodID(type, "setRequestedOrientation", "(I)V"))
      env->CallVoidMethod(activity, method, value);
    env->DeleteLocalRef(type);
    vm->DetachCurrentThread();
  }

  void load() {
    auto folder = unpack(app);
    setRoot(folder);
    world = World::parse(rylvo::load((folder / "scene.json").string()), folder);
    world.origin = "scene.json";
    // Beside the game folder, which is replaced when the app is updated: saves survive updates.
    world.saves = fs::path(app->activity->internalDataPath) / "saves";
    if (!assetText(app->activity->assetManager, "game/dev.txt").empty() && !devOpen) {
      try { // Built with --dev: adb forward tcp:7878 localabstract:rylvo-dev
        dev.listenAbstract("rylvo-dev");
        devOpen = true;
        LOG("dev channel on @rylvo-dev (adb forward tcp:7878 localabstract:rylvo-dev)");
      } catch (const Error &error) {
        LOG("%s", error.what());
      }
    }
    loaded = true;
    LOG("playing %s %s", world.game.title.c_str(), world.game.version.c_str());
    orientation();
    speakers = std::make_unique<AudioPlayer>();
    speakers->update(world);
  }

  void frame() {
    auto now = std::chrono::steady_clock::now();
    double dt = std::min(.25, std::chrono::duration<double>(now - last).count());
    last = now;
    held();
    dev.hold(world);
    dev.poll(world, physics, renderer->gl().width(), renderer->gl().height());
    left += dt * 60;
    if (dev.paused)
      left = 0;
    if (left >= 1) {
      try {
        auto events = advanceWorld(physics, world, int(left));
        dev.record(events);
        for (const auto &e : events.value("triggers", Json::array())) { // Readable with adb logcat
          LOG("trigger %s %s %s", e["trigger"].get<std::string>().c_str(),
              e["event"].get<std::string>().c_str(), e["entity"].get<std::string>().c_str());
          for (const auto &line : e.value("log", Json::array()))
            LOG("log %s: %s", e["trigger"].get<std::string>().c_str(),
                line.get<std::string>().c_str());
          for (const auto &error : e.value("errors", Json::array()))
            LOG("trigger %s action failed: %s", e["trigger"].get<std::string>().c_str(),
                error.get<std::string>().c_str());
        }
      } catch (const Error &error) { // Leaving the world stops motion; the game keeps running
        LOG("%s", error.what());
      }
      left -= int(left);
    }
    speakers->update(world);
    int w = renderer->gl().width(), h = renderer->gl().height();
    if (w < 2 || h < 2)
      return;
    renderer->present(world, w, h);
    renderer->gl().present();
    if (!shown) {
      shown = true;
      LOG("first frame %dx%d on %s", w, h, renderer->gpu());
    }
  }
};

void command(android_app *app, int32_t cmd) {
  auto &g = *static_cast<App *>(app->userData);
  switch (cmd) {
  case APP_CMD_INIT_WINDOW:
    if (!app->window)
      break;
    try {
      if (!g.renderer)
        g.renderer = std::make_unique<Renderer>(true);
      g.window = g.renderer->gl().attach(app->window);
      g.renderer->invalidate();
    } catch (const std::exception &error) {
      LOG("cannot start OpenGL ES 3: %s", error.what());
      ANativeActivity_finish(app->activity);
    }
    break;
  case APP_CMD_TERM_WINDOW:
    if (g.renderer)
      g.renderer->gl().detach();
    g.window = false;
    break;
  case APP_CMD_GAINED_FOCUS:
    g.focused = true;
    g.last = std::chrono::steady_clock::now();
    break;
  case APP_CMD_LOST_FOCUS:
    g.focused = false;
    g.touches.clear();
    break;
  default:
    break;
  }
}

int32_t input(android_app *app, AInputEvent *event) {
  return static_cast<App *>(app->userData)->input(event);
}
} // namespace

void android_main(android_app *app) {
  App game;
  game.app = app;
  app->userData = &game;
  app->onAppCmd = command;
  app->onInputEvent = input;
  ANativeActivity_setWindowFlags(app->activity,
                                 AWINDOW_FLAG_KEEP_SCREEN_ON | AWINDOW_FLAG_FULLSCREEN, 0);
  try {
    game.load();
  } catch (const std::exception &error) {
    LOG("cannot load the game: %s", error.what());
    ANativeActivity_finish(app->activity);
  }
  while (!app->destroyRequested) {
    bool active = game.focused && game.window && game.loaded;
    android_poll_source *source = nullptr;
    int events = 0;
    while (ALooper_pollOnce(active ? 0 : -1, nullptr, &events,
                            reinterpret_cast<void **>(&source)) >= 0) {
      if (source)
        source->process(app, source);
      if (app->destroyRequested)
        break;
      active = game.focused && game.window && game.loaded;
    }
    if (!app->destroyRequested && game.focused && game.window && game.loaded)
      game.frame();
  }
  game.speakers.reset();
  game.renderer.reset();
}
