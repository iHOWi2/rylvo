#include "video.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <signal.h>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

namespace rylvo {
namespace fs = std::filesystem;
namespace {
[[noreturn]] void invalid(const std::string &message) { throw Error("invalid_request", message); }

struct Codec {
  const char *encoder;
  int maxCrf;
  std::vector<std::string> containers;
};
const std::map<std::string, Codec> &codecs() {
  static const std::map<std::string, Codec> table = {
      {"h264", {"libx264", 51, {".mp4", ".mkv", ".mov"}}},
      {"h265", {"libx265", 51, {".mp4", ".mkv", ".mov"}}},
      {"av1", {"libsvtav1", 63, {".mp4", ".mkv", ".webm"}}},
      {"vp9", {"libvpx-vp9", 63, {".webm", ".mkv", ".mp4"}}},
      {"prores", {"prores_ks", 0, {".mov", ".mkv"}}},
      {"png", {"", 0, {""}}}};
  return table;
}
std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return char(std::tolower(c)); });
  return text;
}
std::string tail(const fs::path &log) {
  std::ifstream in(log, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
    text.pop_back();
  if (text.size() > 600)
    text = "..." + text.substr(text.size() - 600);
  return text.empty() ? "no output" : text;
}
std::string ffmpeg() {
  auto custom = std::getenv("RYLVO_FFMPEG");
  return custom && *custom ? custom : "ffmpeg";
}
const char *installHint =
    "ffmpeg is needed for video; install it (apt install ffmpeg, pkg install ffmpeg, brew "
    "install ffmpeg or winget install ffmpeg), set RYLVO_FFMPEG, or record with codec png";
} // namespace

Json VideoFormat::describe() const {
  Json info = {{"codec", codec}, {"quality", quality}};
  if (codec != "png" && codec != "prores")
    info["crf"] = crf;
  if (codec != "png")
    info["bit_depth"] = bitDepth;
  return info;
}

VideoFormat videoFormat(const Json &request, const fs::path &file, int width, int height) {
  VideoFormat f;
  auto extension = lower(file.extension().string());
  auto codec = request.find("codec");
  if (codec != request.end()) {
    if (!codec->is_string() || !codecs().contains(codec->get<std::string>()))
      invalid("codec: expected one of h264, h265, av1, vp9, prores, png");
    f.codec = codec->get<std::string>();
  } else if (extension == ".webm")
    f.codec = "vp9";
  else if (extension == ".mp4" || extension == ".mkv" || extension == ".mov")
    f.codec = "h264";
  else if (extension.empty())
    f.codec = "png";
  else
    invalid("file: use .mp4, .mkv, .mov or .webm, or a folder with codec png");
  const auto &spec = codecs().at(f.codec);
  if (std::find(spec.containers.begin(), spec.containers.end(), extension) ==
      spec.containers.end()) {
    std::string list;
    for (const auto &c : spec.containers)
      list += (list.empty() ? "" : ", ") + (c.empty() ? std::string("a folder") : c);
    invalid("file: codec " + f.codec + " needs " + list);
  }
  // Quality: a named level or a CRF number (lower is better).
  f.quality = "standard";
  auto quality = request.find("quality");
  std::map<std::string, std::array<int, 2>> levels = {// crf for x264/x265, crf for av1/vp9
                                                      {"draft", {28, 40}},
                                                      {"standard", {20, 32}},
                                                      {"high", {16, 24}},
                                                      {"lossless", {0, 0}}};
  bool wide = spec.maxCrf == 63;
  f.crf = levels.at("standard")[wide];
  if (quality != request.end()) {
    if (quality->is_string() && levels.contains(quality->get<std::string>())) {
      f.quality = quality->get<std::string>();
      f.crf = levels.at(f.quality)[wide];
    } else if (quality->is_number_integer() && quality->get<int>() >= 0 &&
               quality->get<int>() <= std::max(spec.maxCrf, 0)) {
      f.quality = "crf";
      f.crf = quality->get<int>();
    } else
      invalid("quality: expected draft, standard, high, lossless or a CRF from 0 to " +
              std::to_string(std::max(spec.maxCrf, 51)));
  }
  if (auto depth = request.find("bit_depth"); depth != request.end()) {
    if (!depth->is_number_integer() || (depth->get<int>() != 8 && depth->get<int>() != 10))
      invalid("bit_depth: expected 8 or 10");
    f.bitDepth = depth->get<int>();
  } else if (f.codec == "prores")
    f.bitDepth = 10;
  if (f.codec == "png") {
    f.bitDepth = 8;
    return f;
  }
  if (f.codec == "prores" && f.bitDepth != 10)
    invalid("bit_depth: prores is always 10-bit");
  if (f.codec == "prores" && f.quality == "lossless")
    invalid("quality: prores is never lossless; use h264, h265, vp9 or png");
  bool full = f.quality == "lossless"; // 4:4:4 keeps every pixel's colour
  if (!full && f.codec != "prores" && (width % 2 || height % 2))
    invalid("width and height must be even for 4:2:0 video");
  std::string pixels = f.codec == "prores" ? "yuv422p10le"
                       : full              ? (f.bitDepth == 10 ? "yuv444p10le" : "yuv444p")
                                           : (f.bitDepth == 10 ? "yuv420p10le" : "yuv420p");
  auto &a = f.arguments;
  a = {"-c:v", spec.encoder};
  std::string speed = f.quality == "draft" ? "veryfast" : f.quality == "high" ? "slow" : "medium";
  if (f.codec == "h264" || f.codec == "h265") {
    a.insert(a.end(), {"-preset", speed});
    if (full)
      a.insert(a.end(), {"-qp", "0"});
    else
      a.insert(a.end(), {"-crf", std::to_string(f.crf)});
    if (f.codec == "h265")
      a.insert(a.end(), {"-tag:v", "hvc1", "-x265-params",
                         full ? "log-level=error:lossless=1" : "log-level=error"});
  } else if (f.codec == "av1") {
    // SVT-AV1 has no lossless mode (its CRF starts at 1); refuse instead of pretending.
    if (full || f.crf == 0)
      invalid("quality: av1 (SVT-AV1) has no lossless mode; use h264, h265, vp9 or png for "
              "lossless, or a CRF from 1 to 63");
    a.insert(a.end(), {"-preset",
                       f.quality == "draft"  ? "10"
                       : f.quality == "high" ? "4"
                                             : "7",
                       "-crf", std::to_string(f.crf)});
  } else if (f.codec == "vp9") {
    if (full)
      a.insert(a.end(), {"-lossless", "1"});
    else
      a.insert(a.end(), {"-crf", std::to_string(f.crf), "-b:v", "0"});
    a.insert(a.end(), {"-row-mt", "1", "-deadline", "good", "-cpu-used",
                       f.quality == "draft"  ? "5"
                       : f.quality == "high" ? "1"
                                             : "3"});
  } else if (f.codec == "prores") {
    a.insert(a.end(), {"-profile:v",
                       f.quality == "draft"          ? "1"
                       : f.quality == "high" || full ? "4"
                                                     : "3",
                       "-vendor", "apl0"});
  }
  a.insert(a.end(), {"-pix_fmt", pixels});
  if (extension == ".mp4" || extension == ".mov")
    a.insert(a.end(), {"-movflags", "+faststart"});
  return f;
}

#ifdef _WIN32
struct Encoder::Impl {
  HANDLE input = nullptr, process = nullptr;
  fs::path file, temporary, log;
  bool done = false;
};
#else
struct Encoder::Impl {
  int input = -1;
  pid_t pid = -1;
  fs::path file, temporary, log;
  bool done = false;
};
#endif

Encoder::Encoder(const fs::path &file, int width, int height, double fps, const VideoFormat &format)
    : impl(std::make_unique<Impl>()) {
  auto &s = *impl;
  s.file = file;
  s.temporary = file;
  s.temporary.replace_extension(".rylvo-tmp-" + std::to_string(std::rand()) +
                                file.extension().string());
  s.log =
      fs::temp_directory_path() / ("rylvo-ffmpeg-" + std::to_string(std::rand()) + "-" +
                                   std::to_string(width) + "x" + std::to_string(height) + ".log");
  char rate[32];
  std::snprintf(rate, sizeof(rate), "%.6g", fps);
  std::vector<std::string> args = {
      ffmpeg(),     "-hide_banner", "-loglevel",
      "error",      "-nostdin",     "-y",
      "-f",         "rawvideo",     "-pix_fmt",
      "rgba",       "-s",           std::to_string(width) + "x" + std::to_string(height),
      "-framerate", rate,           "-i",
      "-",          "-vf",          "vflip",
      "-an"};
  args.insert(args.end(), format.arguments.begin(), format.arguments.end());
  args.push_back(s.temporary.string());
#ifdef _WIN32
  std::wstring command;
  for (const auto &arg : args) {
    if (arg.find('"') != std::string::npos)
      invalid("file: unexpected quote in path");
    command += (command.empty() ? L"\"" : L" \"") + fs::path(arg).wstring() + L"\"";
  }
  SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
  HANDLE read = nullptr;
  if (!CreatePipe(&read, &s.input, &inherit, 1 << 20))
    throw Error("io_error", "cannot create a pipe for ffmpeg");
  SetHandleInformation(s.input, HANDLE_FLAG_INHERIT, 0);
  HANDLE log = CreateFileW(s.log.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  HANDLE null =
      CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = read;
  startup.hStdOutput = null;
  startup.hStdError = log;
  PROCESS_INFORMATION info{};
  BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                nullptr, nullptr, &startup, &info);
  CloseHandle(read);
  CloseHandle(log);
  CloseHandle(null);
  if (!started) {
    CloseHandle(s.input);
    s.input = nullptr;
    throw Error("unavailable", installHint);
  }
  CloseHandle(info.hThread);
  s.process = info.hProcess;
#else
  static bool ignored = (std::signal(SIGPIPE, SIG_IGN), true);
  (void)ignored;
  int fds[2];
  if (pipe(fds))
    throw Error("io_error", "cannot create a pipe for ffmpeg");
  fcntl(fds[1], F_SETFD, FD_CLOEXEC);
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_adddup2(&actions, fds[0], 0);
  posix_spawn_file_actions_addclose(&actions, fds[0]);
  posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&actions, 2, s.log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  std::vector<char *> argv;
  for (auto &arg : args)
    argv.push_back(arg.data());
  argv.push_back(nullptr);
  int error = posix_spawnp(&s.pid, argv[0], &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  close(fds[0]);
  if (error) {
    close(fds[1]);
    throw Error("unavailable", installHint);
  }
  s.input = fds[1];
#endif
}

void Encoder::write(const std::vector<unsigned char> &rgba) {
  auto &s = *impl;
  const unsigned char *data = rgba.data();
  size_t left = rgba.size();
  while (left) {
#ifdef _WIN32
    DWORD written = 0;
    if (!WriteFile(s.input, data, DWORD(std::min<size_t>(left, 1 << 30)), &written, nullptr))
      written = 0;
    if (!written) {
#else
    auto written = ::write(s.input, data, left);
    if (written < 0 && errno == EINTR)
      continue;
    if (written <= 0) {
#endif
      stop(false); // Reports ffmpeg's own error, never commits a partial file
      throw Error("encoder_failed", "ffmpeg stopped reading frames");
    }
    data += written;
    left -= size_t(written);
  }
}

void Encoder::finish(const fs::path &audio) { stop(true, audio); }

namespace {
// Runs ffmpeg to completion (no shell, no stdin); stderr goes to log. Returns the exit code.
int run(std::vector<std::string> args, const fs::path &log) {
#ifdef _WIN32
  std::wstring command;
  for (const auto &arg : args) {
    if (arg.find('"') != std::string::npos)
      invalid("file: unexpected quote in path");
    command += (command.empty() ? L"\"" : L" \"") + fs::path(arg).wstring() + L"\"";
  }
  SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
  HANDLE out = CreateFileW(log.wstring().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  HANDLE null =
      CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                  &inherit, OPEN_EXISTING, 0, nullptr);
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = null;
  startup.hStdOutput = null;
  startup.hStdError = out;
  PROCESS_INFORMATION info{};
  BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                nullptr, nullptr, &startup, &info);
  CloseHandle(out);
  CloseHandle(null);
  if (!started)
    return 9009;
  CloseHandle(info.hThread);
  WaitForSingleObject(info.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(info.hProcess, &code);
  CloseHandle(info.hProcess);
  return int(code);
#else
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
  posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
  posix_spawn_file_actions_addopen(&actions, 2, log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  std::vector<char *> argv;
  for (auto &arg : args)
    argv.push_back(arg.data());
  argv.push_back(nullptr);
  pid_t pid = -1;
  int error = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&actions);
  if (error)
    return 127;
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  return WIFEXITED(status) ? WEXITSTATUS(status) : 1;
#endif
}
} // namespace

void Encoder::stop(bool commit, const fs::path &audio) {
  auto &s = *impl;
  if (s.done)
    return;
  s.done = true;
  bool ok;
#ifdef _WIN32
  CloseHandle(s.input);
  WaitForSingleObject(s.process, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(s.process, &code);
  CloseHandle(s.process);
  ok = code == 0;
  bool missing = code == 9009;
#else
  close(s.input);
  int status = 0;
  waitpid(s.pid, &status, 0);
  ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
  bool missing = WIFEXITED(status) && WEXITSTATUS(status) == 127;
#endif
  std::error_code ignore;
  if (!ok) {
    auto message = missing ? std::string(installHint) : "ffmpeg failed: " + tail(s.log);
    fs::remove(s.temporary, ignore);
    fs::remove(s.log, ignore);
    throw Error(missing ? "unavailable" : "encoder_failed", message);
  }
  fs::remove(s.log, ignore);
  if (!commit) {
    fs::remove(s.temporary, ignore);
    return;
  }
  if (!audio.empty()) { // Second pass: copy the video stream and add the sound track
    auto muxed = s.temporary;
    muxed.replace_extension(".rylvo-mux-" + std::to_string(std::rand()) +
                            s.file.extension().string());
    auto extension = s.file.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    bool webm = extension == ".webm";
    int code = run({ffmpeg(),      "-hide_banner",
                    "-loglevel",   "error",
                    "-nostdin",    "-y",
                    "-i",          s.temporary.string(),
                    "-i",          audio.string(),
                    "-map",        "0:v",
                    "-map",        "1:a",
                    "-c:v",        "copy",
                    "-c:a",        webm ? "libopus" : "aac",
                    "-b:a",        webm ? "160k" : "192k",
                    muxed.string()},
                   s.log);
    fs::remove(s.temporary, ignore);
    if (code != 0) {
      auto message = "ffmpeg could not add the sound track: " + tail(s.log);
      fs::remove(muxed, ignore);
      fs::remove(s.log, ignore);
      throw Error("encoder_failed", message);
    }
    fs::remove(s.log, ignore);
    s.temporary = muxed;
  }
  std::error_code error;
  fs::rename(s.temporary, s.file, error);
  if (error) {
    fs::remove(s.temporary, ignore);
    throw Error("io_error", "cannot replace " + s.file.string() + ": " + error.message());
  }
}

void Encoder::abort() noexcept {
  auto &s = *impl;
  if (s.done)
    return;
  s.done = true;
#ifdef _WIN32
  CloseHandle(s.input);
  TerminateProcess(s.process, 1);
  WaitForSingleObject(s.process, INFINITE);
  CloseHandle(s.process);
#else
  close(s.input);
  kill(s.pid, SIGKILL);
  int status = 0;
  while (waitpid(s.pid, &status, 0) < 0 && errno == EINTR) {
  }
#endif
  std::error_code ignore;
  fs::remove(s.temporary, ignore); // Only this attempt's files; the target is never touched
  fs::remove(s.log, ignore);
}

Encoder::~Encoder() {
  if (impl)
    abort();
}

void downsample(const std::vector<unsigned char> &in, int width, int height, int factor,
                std::vector<unsigned char> &out) {
  static const auto linear = [] {
    std::array<float, 256> table;
    for (int i = 0; i < 256; i++) {
      float c = i / 255.f;
      table[i] = c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
    }
    return table;
  }();
  static const auto encode = [] {
    std::array<unsigned char, 4097> table;
    for (int i = 0; i <= 4096; i++) {
      float c = i / 4096.f;
      c = c <= .0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - .055f;
      table[i] = (unsigned char)std::lround(std::clamp(c, 0.f, 1.f) * 255);
    }
    return table;
  }();
  int w = width / factor, h = height / factor;
  out.resize(size_t(w) * h * 4);
  float area = 1.f / float(factor * factor);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      float sum[4] = {};
      for (int dy = 0; dy < factor; dy++) {
        const unsigned char *p = &in[(size_t(y * factor + dy) * width + size_t(x) * factor) * 4];
        for (int dx = 0; dx < factor; dx++, p += 4) {
          sum[0] += linear[p[0]];
          sum[1] += linear[p[1]];
          sum[2] += linear[p[2]];
          sum[3] += p[3];
        }
      }
      unsigned char *q = &out[(size_t(y) * w + x) * 4];
      for (int c = 0; c < 3; c++)
        q[c] = encode[size_t(std::clamp(sum[c] * area, 0.f, 1.f) * 4096 + .5f)];
      q[3] = (unsigned char)std::lround(sum[3] * area);
    }
}
} // namespace rylvo
