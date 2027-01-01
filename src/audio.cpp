#include "audio.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <fstream>
#include <miniaudio.h>

namespace rylvo {
namespace fs = std::filesystem;
namespace {
constexpr double pi = 3.14159265358979323846;
[[noreturn]] void bad(const std::string &path, const std::string &message) {
  throw Error("invalid_field", path + ": " + message);
}
std::string fmt(double v) {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%g", v);
  return buffer;
}
double num(const Json &j, const char *key, double fallback, double lo, double hi,
           const std::string &path) {
  auto it = j.find(key);
  if (it == j.end())
    return fallback;
  if (!it->is_number() || it->get<double>() < lo || it->get<double>() > hi)
    bad(path + "." + key, "expected a number from " + fmt(lo) + " to " + fmt(hi));
  return it->get<double>();
}
bool boolean(const Json &j, const char *key, bool fallback, const std::string &path) {
  auto it = j.find(key);
  if (it == j.end())
    return fallback;
  if (!it->is_boolean())
    bad(path + "." + key, "expected true or false");
  return it->get<bool>();
}
void only(const Json &j, std::initializer_list<const char *> keys, const std::string &path) {
  if (!j.is_object())
    bad(path, "expected an object");
  for (const auto &[key, value] : j.items())
    if (std::none_of(keys.begin(), keys.end(), [&](const char *k) { return key == k; })) {
      std::string list;
      for (auto k : keys)
        list += (list.empty() ? "" : ", ") + std::string(k);
      bad(path + "." + key, "unknown field; expected " + list);
    }
}
} // namespace

// ------------------------------------------------------------------ scene field

std::optional<Sound> parseSound(const Json &j, const std::string &kind, const std::string &path) {
  auto it = j.find("sound");
  if (kind != "sound") {
    if (it != j.end())
      bad(path + ".sound", "only entities of kind sound have a sound");
    return std::nullopt;
  }
  auto where = path + ".sound";
  if (it == j.end())
    bad(where, "required for kind sound: {file or synth, volume, pitch, loop, start, end, spatial, "
               "range}");
  const Json &v = *it;
  only(v, {"file", "synth", "volume", "pitch", "loop", "start", "end", "spatial", "range"}, where);
  if (v.contains("file") == v.contains("synth"))
    bad(where, "give either file (WAV, MP3, FLAC or OGG) or synth");
  Sound s;
  if (v.contains("file")) {
    if (!v["file"].is_string() || v["file"].get_ref<const std::string &>().empty())
      bad(where + ".file", "expected an audio file path");
    s.file = v["file"].get<std::string>();
    s.key = "file:" + s.file;
  } else {
    checkSynth(v["synth"], where + ".synth");
    s.synth = v["synth"];
    s.key = "synth:" + s.synth.dump();
  }
  s.volume = float(num(v, "volume", 1, 0, 4, where));
  s.pitch = float(num(v, "pitch", 1, .25, 4, where));
  s.range = float(num(v, "range", 50, 1, 10000, where));
  s.start = num(v, "start", 0, 0, 86400, where);
  if (v.contains("end")) {
    s.end = num(v, "end", 0, 0, 86400, where);
    if (*s.end <= s.start)
      bad(where + ".end", "must be after start");
  }
  s.loop = boolean(v, "loop", false, where);
  s.spatial = boolean(v, "spatial", true, where);
  s.source = v;
  return s;
}

// ------------------------------------------------------------------ decoding

std::shared_ptr<const AudioClip> loadAudio(const fs::path &file) {
  std::ifstream in(confine(file), std::ios::binary);
  if (!in)
    throw Error("not_found", "missing file " + file.lexically_normal().string());
  std::vector<char> data((std::istreambuf_iterator<char>(in)), {});
  if (data.size() > (64u << 20))
    throw Error("limit", file.string() + ": audio files are limited to 64 MiB");
  auto fail = [&] {
    throw Error("asset_error", file.string() + ": not a WAV, MP3, FLAC or OGG Vorbis file");
  };
  ma_decoder decoder;
  auto probe = ma_decoder_config_init(ma_format_s16, 0, audioRate);
  if (ma_decoder_init_memory(data.data(), data.size(), &probe, &decoder) != MA_SUCCESS)
    fail();
  int channels = decoder.outputChannels >= 2 ? 2 : 1;
  ma_decoder_uninit(&decoder);
  auto config = ma_decoder_config_init(ma_format_s16, ma_uint32(channels), audioRate);
  if (ma_decoder_init_memory(data.data(), data.size(), &config, &decoder) != MA_SUCCESS)
    fail();
  auto clip = std::make_shared<AudioClip>();
  clip->channels = channels;
  const size_t limit = size_t(600) * audioRate;
  std::vector<int16_t> chunk(4096 * size_t(channels));
  size_t frames = 0;
  while (true) {
    ma_uint64 read = 0;
    auto result = ma_decoder_read_pcm_frames(&decoder, chunk.data(), 4096, &read);
    if (read == 0)
      break;
    clip->samples.insert(clip->samples.end(), chunk.begin(), chunk.begin() + long(read) * channels);
    frames += size_t(read);
    if (frames > limit) {
      ma_decoder_uninit(&decoder);
      throw Error("limit", file.string() + ": sounds are limited to 10 minutes");
    }
    if (result != MA_SUCCESS)
      break;
  }
  ma_decoder_uninit(&decoder);
  if (clip->samples.empty())
    fail();
  return clip;
}

// ------------------------------------------------------------------ synthesizer

Json synthPresets() {
  static const Json presets = Json::parse(R"json({
  "beep": [{"wave": "sine", "frequency": 880, "duration": 0.15, "release": 0.05}],
  "coin": [{"wave": "square", "frequency": 988, "duration": 0.07, "release": 0.01, "volume": 0.5},
           {"wave": "square", "frequency": 1319, "start": 0.07, "duration": 0.3, "decay": 0.3, "sustain": 0, "volume": 0.5}],
  "jump": [{"wave": "square", "frequency": 220, "frequency_end": 660, "duration": 0.22, "decay": 0.22, "sustain": 0.2, "volume": 0.5}],
  "laser": [{"wave": "saw", "frequency": 1600, "frequency_end": 180, "duration": 0.3, "decay": 0.3, "sustain": 0, "volume": 0.6,
             "filter": {"type": "lowpass", "cutoff": 5000}}],
  "hit": [{"wave": "noise", "duration": 0.15, "decay": 0.15, "sustain": 0, "filter": {"type": "lowpass", "cutoff": 3000, "cutoff_end": 400}},
          {"wave": "sine", "frequency": 140, "frequency_end": 50, "duration": 0.2, "decay": 0.2, "sustain": 0}],
  "explosion": [{"wave": "noise", "duration": 1.8, "decay": 1.8, "sustain": 0, "volume": 1.2,
                 "filter": {"type": "lowpass", "cutoff": 1500, "cutoff_end": 120}},
                {"wave": "sine", "frequency": 70, "frequency_end": 28, "duration": 1.2, "decay": 1.2, "sustain": 0, "volume": 0.9}],
  "thunder": [{"wave": "noise", "duration": 3.5, "attack": 0.02, "decay": 3.4, "sustain": 0, "volume": 1.3,
               "filter": {"type": "lowpass", "cutoff": 600, "cutoff_end": 80, "resonance": 1.2}},
              {"wave": "noise", "duration": 0.3, "decay": 0.3, "sustain": 0, "volume": 0.8, "filter": {"type": "bandpass", "cutoff": 1800}}],
  "footstep": [{"wave": "noise", "duration": 0.09, "decay": 0.08, "sustain": 0, "volume": 0.8,
                "filter": {"type": "bandpass", "cutoff": 700, "resonance": 1.5}}],
  "splash": [{"wave": "noise", "duration": 0.8, "attack": 0.01, "decay": 0.75, "sustain": 0,
              "filter": {"type": "bandpass", "cutoff": 2200, "cutoff_end": 600, "resonance": 0.8}}],
  "wind": [{"wave": "noise", "duration": 6, "attack": 1, "release": 1, "volume": 0.7,
            "filter": {"type": "lowpass", "cutoff": 450, "resonance": 2}, "tremolo": {"rate": 0.25, "depth": 0.6}}],
  "rain": [{"wave": "noise", "duration": 6, "attack": 0.5, "release": 0.5, "volume": 0.35, "filter": {"type": "highpass", "cutoff": 2500}}],
  "engine": [{"wave": "saw", "frequency": 55, "duration": 4, "attack": 0.2, "release": 0.3, "volume": 0.6,
              "filter": {"type": "lowpass", "cutoff": 800}, "vibrato": {"rate": 9, "depth": 0.3}},
             {"wave": "square", "frequency": 110, "duration": 4, "attack": 0.2, "release": 0.3, "volume": 0.2,
              "filter": {"type": "lowpass", "cutoff": 600}}],
  "click": [{"wave": "square", "frequency": 2200, "duration": 0.015, "release": 0.01, "volume": 0.4}],
  "alarm": [{"wave": "square", "frequency": 880, "duration": 1.5, "release": 0.05, "volume": 0.4, "vibrato": {"rate": 3, "depth": 5}}],
  "powerup": [{"wave": "triangle", "frequency": 300, "frequency_end": 1200, "duration": 0.5, "release": 0.1,
               "vibrato": {"rate": 18, "depth": 1}}]
})json");
  return presets;
}

namespace {
struct Layer {
  int wave = 0; // sine, square, saw, triangle, noise
  double frequency = 440, frequencyEnd = 440, start = 0, duration = .5, attack = .005, decay = 0,
         sustain = 1, release = .05, volume = 1, duty = .5, cutoff = 0, cutoffEnd = 0,
         resonance = .707, vibratoRate = 0, vibratoDepth = 0, tremoloRate = 0, tremoloDepth = 0;
  bool exponential = true;
  int filter = 0; // none, lowpass, highpass, bandpass
};
Layer layer(const Json &j, const std::string &path) {
  only(j,
       {"wave", "frequency", "frequency_end", "curve", "start", "duration", "attack", "decay",
        "sustain", "release", "volume", "duty", "filter", "vibrato", "tremolo"},
       path);
  Layer l;
  static const std::vector<std::string> waves = {"sine", "square", "saw", "triangle", "noise"};
  if (auto w = j.find("wave"); w != j.end()) {
    auto found =
        w->is_string() ? std::find(waves.begin(), waves.end(), w->get<std::string>()) : waves.end();
    if (found == waves.end())
      bad(path + ".wave", "expected sine, square, saw, triangle or noise");
    l.wave = int(found - waves.begin());
  }
  l.frequency = num(j, "frequency", 440, 20, 20000, path);
  l.frequencyEnd = num(j, "frequency_end", l.frequency, 20, 20000, path);
  if (auto c = j.find("curve"); c != j.end()) {
    if (*c != "linear" && *c != "exponential")
      bad(path + ".curve", "expected linear or exponential");
    l.exponential = *c == "exponential";
  }
  l.start = num(j, "start", 0, 0, 30, path);
  l.duration = num(j, "duration", .5, .001, 30, path);
  l.attack = num(j, "attack", .005, 0, 10, path);
  l.decay = num(j, "decay", 0, 0, 10, path);
  l.sustain = num(j, "sustain", 1, 0, 1, path);
  l.release = num(j, "release", .05, 0, 10, path);
  l.volume = num(j, "volume", 1, 0, 2, path);
  l.duty = num(j, "duty", .5, .05, .95, path);
  if (auto f = j.find("filter"); f != j.end()) {
    auto at = path + ".filter";
    only(*f, {"type", "cutoff", "cutoff_end", "resonance"}, at);
    static const std::vector<std::string> types = {"lowpass", "highpass", "bandpass"};
    auto t = f->find("type");
    auto found = t != f->end() && t->is_string()
                     ? std::find(types.begin(), types.end(), t->get<std::string>())
                     : types.end();
    if (found == types.end())
      bad(at + ".type", "expected lowpass, highpass or bandpass");
    l.filter = int(found - types.begin()) + 1;
    l.cutoff = num(*f, "cutoff", 1000, 20, 20000, at);
    l.cutoffEnd = num(*f, "cutoff_end", l.cutoff, 20, 20000, at);
    l.resonance = num(*f, "resonance", .707, .3, 20, at);
  }
  if (auto v = j.find("vibrato"); v != j.end()) {
    only(*v, {"rate", "depth"}, path + ".vibrato");
    l.vibratoRate = num(*v, "rate", 5, 0, 40, path + ".vibrato");
    l.vibratoDepth = num(*v, "depth", .5, 0, 24, path + ".vibrato");
  }
  if (auto v = j.find("tremolo"); v != j.end()) {
    only(*v, {"rate", "depth"}, path + ".tremolo");
    l.tremoloRate = num(*v, "rate", 5, 0, 40, path + ".tremolo");
    l.tremoloDepth = num(*v, "depth", .5, 0, 1, path + ".tremolo");
  }
  return l;
}
struct Spec {
  std::vector<Layer> layers;
  double volume = 1, tune = 0, stretch = 1, echoDelay = 0, echoFeedback = 0, echoMix = 0;
  uint32_t seed = 1;
};
Spec spec(const Json &j, const std::string &path) {
  only(j, {"preset", "layers", "volume", "tune", "stretch", "seed", "echo"}, path);
  Spec s;
  Json layers = Json::array();
  if (auto p = j.find("preset"); p != j.end()) {
    auto presets = synthPresets();
    if (!p->is_string() || !presets.contains(p->get<std::string>())) {
      std::string list;
      for (const auto &[name, value] : presets.items())
        list += (list.empty() ? "" : ", ") + name;
      bad(path + ".preset", "expected one of " + list);
    }
    layers = presets[p->get<std::string>()];
  }
  if (auto l = j.find("layers"); l != j.end())
    layers = *l; // Your own layers replace the preset's
  if (!layers.is_array() || layers.empty() || layers.size() > 16)
    bad(path, "give a preset or 1 to 16 layers");
  double work = 0;
  for (size_t i = 0; i < layers.size(); i++) {
    s.layers.push_back(layer(layers[i], path + ".layers[" + std::to_string(i) + "]"));
    work += s.layers.back().duration + s.layers.back().release;
  }
  s.volume = num(j, "volume", 1, 0, 4, path);
  s.tune = num(j, "tune", 0, -48, 48, path);
  s.stretch = num(j, "stretch", 1, .25, 4, path);
  s.seed = uint32_t(num(j, "seed", 1, 0, 4294967295.0, path));
  if (work * s.stretch > 120)
    throw Error("limit", path + ": layers may add up to at most 120 seconds of sound");
  if (auto e = j.find("echo"); e != j.end()) {
    only(*e, {"delay", "feedback", "mix"}, path + ".echo");
    s.echoDelay = num(*e, "delay", .25, .01, 2, path + ".echo");
    s.echoFeedback = num(*e, "feedback", .4, 0, .95, path + ".echo");
    s.echoMix = num(*e, "mix", .35, 0, 1, path + ".echo");
  }
  return s;
}
// RBJ biquad, coefficients refreshed as the cutoff sweeps.
struct Biquad {
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
  void set(int type, double cutoff, double q) {
    double w = 2 * pi * std::min(cutoff, audioRate * .45) / audioRate, c = std::cos(w),
           alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
    if (type == 1)
      b0 = (1 - c) / 2, b1 = 1 - c, b2 = (1 - c) / 2;
    else if (type == 2)
      b0 = (1 + c) / 2, b1 = -(1 + c), b2 = (1 + c) / 2;
    else
      b0 = alpha, b1 = 0, b2 = -alpha;
    a1 = -2 * c, a2 = 1 - alpha;
    b0 /= a0, b1 /= a0, b2 /= a0, a1 /= a0, a2 /= a0;
  }
  double run(double x) {
    double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
    x2 = x1, x1 = x, y2 = y1, y1 = y;
    return y;
  }
};
double sweep(double from, double to, double u, bool exponential) {
  return exponential ? from * std::pow(to / from, u) : from + (to - from) * u;
}
double envelope(const Layer &l, double t, double stretch) {
  double attack = l.attack * stretch, decay = l.decay * stretch, duration = l.duration * stretch,
         release = l.release * stretch;
  auto held = [&](double x) {
    if (x < attack)
      return x / attack;
    if (x < attack + decay)
      return 1 - (1 - l.sustain) * (x - attack) / decay;
    return l.sustain;
  };
  if (t < 0)
    return 0;
  if (t < duration)
    return held(t);
  if (release <= 0 || t >= duration + release)
    return 0;
  return held(duration) * (1 - (t - duration) / release);
}
} // namespace

void checkSynth(const Json &j, const std::string &path) { spec(j, path); }

std::shared_ptr<const AudioClip> synthesize(const Json &j, const std::string &path) {
  auto s = spec(j, path);
  double length = 0;
  for (const auto &l : s.layers)
    length = std::max(length, (l.start + l.duration + l.release) * s.stretch);
  if (s.echoFeedback > 0)
    length += s.echoDelay * std::min(30.0, std::ceil(std::log(.001) / std::log(s.echoFeedback)));
  length = std::min(length + .01, 30.0);
  size_t n = size_t(length * audioRate);
  std::vector<double> out(n, 0);
  uint32_t noise = s.seed * 2654435761u + 12345u;
  double tune = std::pow(2.0, s.tune / 12);
  for (const auto &l : s.layers) {
    Biquad filter;
    double phase = 0;
    size_t first = size_t(l.start * s.stretch * audioRate);
    double span = (l.duration + l.release) * s.stretch;
    for (size_t i = first; i < n; i++) {
      double t = double(i - first) / audioRate;
      if (t > span)
        break;
      double u = std::clamp(t / (l.duration * s.stretch), 0.0, 1.0);
      double f = sweep(l.frequency, l.frequencyEnd, u, l.exponential) * tune;
      if (l.vibratoDepth > 0)
        f *= std::pow(2.0, l.vibratoDepth * std::sin(2 * pi * l.vibratoRate * t) / 12);
      phase += f / audioRate;
      phase -= std::floor(phase);
      double x;
      switch (l.wave) {
      case 0:
        x = std::sin(2 * pi * phase);
        break;
      case 1:
        x = phase < l.duty ? 1 : -1;
        break;
      case 2:
        x = 2 * phase - 1;
        break;
      case 3:
        x = 4 * std::abs(phase - .5) - 1;
        break;
      default:
        noise ^= noise << 13, noise ^= noise >> 17, noise ^= noise << 5;
        x = double(noise) / 2147483648.0 - 1;
      }
      if (l.filter) {
        if ((i - first) % 16 == 0)
          filter.set(l.filter, sweep(l.cutoff, l.cutoffEnd, u, true), l.resonance);
        x = filter.run(x);
      }
      double a = envelope(l, t, s.stretch) * l.volume;
      if (l.tremoloDepth > 0)
        a *= 1 - l.tremoloDepth * (.5 + .5 * std::sin(2 * pi * l.tremoloRate * t));
      out[i] += x * a;
    }
  }
  if (s.echoFeedback > 0 || s.echoMix > 0) {
    size_t d = size_t(s.echoDelay * audioRate);
    std::vector<double> wet(n, 0);
    for (size_t i = 0; i < n; i++)
      wet[i] = (i >= d ? out[i - d] + s.echoFeedback * wet[i - d] : 0);
    for (size_t i = 0; i < n; i++)
      out[i] += wet[i] * s.echoMix;
  }
  auto clip = std::make_shared<AudioClip>();
  clip->samples.resize(n);
  for (size_t i = 0; i < n; i++)
    clip->samples[i] = int16_t(std::lround(std::tanh(out[i] * s.volume) * 32767));
  return clip;
}

// ------------------------------------------------------------------ mixing

Ear listener(const World &world) {
  auto b = world.basis();
  return {world.camera, b.right, b.forward};
}

std::vector<Voice> voices(const World &world) {
  std::vector<Voice> out;
  for (const auto &[id, e] : world.entities) {
    if (!e.sound)
      continue;
    auto clip = world.sounds.find(e.sound->key);
    if (clip == world.sounds.end())
      continue;
    Voice v;
    v.id = id;
    v.clip = clip->second;
    v.start = e.sound->start;
    v.end = e.sound->end ? *e.sound->end : 1e300;
    v.volume = e.sound->volume;
    v.pitch = e.sound->pitch;
    v.range = e.sound->range;
    v.loop = e.sound->loop;
    v.spatial = e.sound->spatial;
    v.position = e.position;
    out.push_back(std::move(v));
  }
  return out;
}

std::pair<float, float> gains(const Voice &v, const Ear &ear) {
  if (!v.spatial)
    return {v.volume, v.volume};
  Vec d = v.position - ear.position;
  float distance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
  float g = v.volume * std::min(1.f, 2.f / std::max(distance, 1e-3f)); // Inverse distance, 2 m
  g *= std::clamp((v.range - distance) / (.3f * v.range), 0.f, 1.f);   // Fades out at range
  float x = 0, behind = 1;
  if (distance > 1e-3f) {
    x = (d.x * ear.right.x + d.y * ear.right.y + d.z * ear.right.z) / distance;
    if (d.x * ear.forward.x + d.y * ear.forward.y + d.z * ear.forward.z < 0)
      behind = .85f; // A little duller from behind
  }
  float a = float((std::clamp(x, -1.f, 1.f) + 1) * pi / 4);
  return {std::cos(a) * g * behind, std::sin(a) * g * behind};
}

namespace {
// The clip's sample at a time in seconds (linear interpolation); false past the end.
bool sample(const Voice &v, double t, float &left, float &right) {
  if (t < v.start || t >= v.end)
    return false;
  const auto &c = *v.clip;
  size_t frames = c.samples.size() / size_t(c.channels);
  if (frames < 2)
    return false;
  double position = (t - v.start) * v.pitch * audioRate;
  if (v.loop)
    position = std::fmod(position, double(frames));
  else if (position >= double(frames - 1))
    return false;
  size_t i = size_t(position);
  size_t j = v.loop ? (i + 1) % frames : std::min(i + 1, frames - 1);
  float w = float(position - double(i));
  auto at = [&](size_t f, int ch) {
    return c.samples[f * size_t(c.channels) + size_t(ch)] / 32768.f;
  };
  if (c.channels == 1) {
    left = right = at(i, 0) * (1 - w) + at(j, 0) * w;
  } else {
    left = at(i, 0) * (1 - w) + at(j, 0) * w;
    right = at(i, 1) * (1 - w) + at(j, 1) * w;
    if (v.spatial)
      left = right = (left + right) * .5f;
  }
  return true;
}
} // namespace

std::vector<float> mix(const std::vector<AudioFrame> &frames, double start, double end) {
  size_t n = size_t(std::max(0.0, std::round((end - start) * audioRate)));
  std::vector<float> out(n * 2, 0);
  for (size_t f = 0; f < frames.size(); f++) {
    double t0 = f == 0 ? start : std::max(frames[f].time, start);
    double t1 = f + 1 < frames.size() ? frames[f + 1].time : end;
    size_t s0 = size_t(std::clamp(std::round((t0 - start) * audioRate), 0.0, double(n)));
    size_t s1 = size_t(std::clamp(std::round((t1 - start) * audioRate), 0.0, double(n)));
    if (s1 <= s0)
      continue;
    for (const auto &v : frames[f].voices) {
      auto [l0, r0] = gains(v, frames[f].ear);
      float l1 = l0, r1 = r0;
      if (f + 1 < frames.size())
        for (const auto &next : frames[f + 1].voices)
          if (next.id == v.id) {
            std::tie(l1, r1) = gains(next, frames[f + 1].ear);
            break;
          }
      if (l0 == 0 && r0 == 0 && l1 == 0 && r1 == 0)
        continue;
      for (size_t s = s0; s < s1; s++) {
        float left, right;
        if (!sample(v, start + double(s) / audioRate, left, right))
          continue;
        float w = float(s - s0) / float(s1 - s0);
        out[2 * s] += left * (l0 + (l1 - l0) * w);
        out[2 * s + 1] += right * (r0 + (r1 - r0) * w);
      }
    }
  }
  for (auto &x : out) // Soft limiter: transparent below -2 dBFS
    if (std::abs(x) > .8f)
      x = std::copysign(.8f + .2f * std::tanh((std::abs(x) - .8f) / .2f), x);
  return out;
}

std::vector<uint8_t> wavFile(const std::vector<float> &stereo) {
  std::vector<uint8_t> out(44 + stereo.size() * 2);
  auto put = [&](size_t at, uint32_t v, int bytes) {
    for (int i = 0; i < bytes; i++)
      out[at + size_t(i)] = uint8_t(v >> (8 * i));
  };
  std::memcpy(out.data(), "RIFF", 4);
  put(4, uint32_t(36 + stereo.size() * 2), 4);
  std::memcpy(out.data() + 8, "WAVEfmt ", 8);
  put(16, 16, 4), put(20, 1, 2), put(22, 2, 2), put(24, audioRate, 4), put(28, audioRate * 4, 4);
  put(32, 4, 2), put(34, 16, 2);
  std::memcpy(out.data() + 36, "data", 4);
  put(40, uint32_t(stereo.size() * 2), 4);
  for (size_t i = 0; i < stereo.size(); i++)
    put(44 + 2 * i, uint16_t(int16_t(std::lround(std::clamp(stereo[i], -1.f, 1.f) * 32767))), 2);
  return out;
}

std::vector<float> toFloat(const AudioClip &clip) {
  std::vector<float> out(clip.samples.size());
  for (size_t i = 0; i < out.size(); i++)
    out[i] = clip.samples[i] / 32768.f;
  return out;
}

// ------------------------------------------------------------------ listening

namespace {
void fft(std::vector<std::complex<float>> &a) {
  size_t n = a.size();
  for (size_t i = 1, j = 0; i < n; i++) {
    size_t bit = n >> 1;
    for (; j & bit; bit >>= 1)
      j ^= bit;
    j ^= bit;
    if (i < j)
      std::swap(a[i], a[j]);
  }
  for (size_t len = 2; len <= n; len <<= 1) {
    float angle = float(-2 * pi / double(len));
    std::complex<float> step(std::cos(angle), std::sin(angle));
    for (size_t i = 0; i < n; i += len) {
      std::complex<float> w(1);
      for (size_t k = 0; k < len / 2; k++) {
        auto u = a[i + k], v = a[i + k + len / 2] * w;
        a[i + k] = u + v;
        a[i + k + len / 2] = u - v;
        w *= step;
      }
    }
  }
}
double decibels(double amplitude) { return amplitude > 1e-9 ? 20 * std::log10(amplitude) : -180; }
std::string note(double hz) {
  static const char *names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  int midi = int(std::lround(69 + 12 * std::log2(hz / 440)));
  return std::string(names[(midi % 12 + 12) % 12]) + std::to_string(midi / 12 - 1);
}
double round2(double v) { return std::round(v * 100) / 100; }
} // namespace

Json analyze(const std::vector<float> &samples, int channels, std::vector<uint8_t> *spectrogram,
             int width, int height) {
  size_t total = samples.size() / size_t(channels);
  size_t n = std::min(total, size_t(120) * audioRate); // The first two minutes are analysed
  std::vector<float> m(n);
  double left2 = 0, right2 = 0, peak = 0, sum2 = 0;
  for (size_t i = 0; i < n; i++) {
    float l = samples[i * size_t(channels)],
          r = channels > 1 ? samples[i * size_t(channels) + 1] : l;
    m[i] = (l + r) * .5f;
    left2 += l * l, right2 += r * r;
    peak = std::max({peak, double(std::abs(l)), double(std::abs(r))});
    sum2 += m[i] * m[i];
  }
  Json out = {{"duration", round2(double(total) / audioRate)}};
  if (n < size_t(audioRate / 50) || peak < 1e-3) {
    out["category"] = "silence";
    out["description"] = n ? "silence (below -60 dBFS)" : "empty";
    out["peak_db"] = round2(decibels(peak));
    if (spectrogram)
      spectrogram->assign(size_t(width) * size_t(height) * 4, 0);
    return out;
  }
  // Loudness in 20 ms windows.
  const size_t window = audioRate / 50;
  std::vector<double> level;
  for (size_t at = 0; at + window <= n; at += window) {
    double s = 0;
    for (size_t i = at; i < at + window; i++)
      s += m[i] * m[i];
    level.push_back(decibels(std::sqrt(s / double(window))));
  }
  if (level.empty())
    level.push_back(decibels(std::sqrt(sum2 / double(n))));
  size_t loudest = size_t(std::max_element(level.begin(), level.end()) - level.begin());
  double top = level[loudest];
  size_t quiet =
      size_t(std::count_if(level.begin(), level.end(), [](double d) { return d < -50; }));
  size_t first = 0;
  while (first < loudest && level[first] < top - 40)
    first++;
  size_t fall = loudest;
  while (fall < level.size() && level[fall] > top - 20)
    fall++;
  bool sustained = fall >= level.size();
  double attack = double(loudest - first) * .02, decay = double(fall - loudest) * .02;
  double activeSeconds = double(level.size() - quiet) * .02;
  // Envelope sketch, 48 characters.
  std::string envelope;
  const char *ramp = " .:-=+*#%@";
  for (int k = 0; k < 48; k++) {
    size_t a = n * size_t(k) / 48, b = std::max(a + 1, n * size_t(k + 1) / 48);
    double s = 0;
    for (size_t i = a; i < b; i++)
      s += m[i] * m[i];
    double d = decibels(std::sqrt(s / double(b - a)));
    envelope += ramp[std::clamp(int((d + 60) / 60 * 9.99), 0, 9)];
  }
  // Spectrum: 2048-point frames, hop 512.
  const size_t size = 2048, hop = 512;
  std::vector<float> hann(size);
  for (size_t i = 0; i < size; i++)
    hann[i] = float(.5 - .5 * std::cos(2 * pi * double(i) / double(size - 1)));
  std::vector<double> flux, frameEnergy, frameFlatness, frameCentroid;
  std::vector<float> previous(size / 2 + 1, 0), columns;
  double centroidSum = 0, rolloffSum = 0, weightSum = 0, bands[3] = {0, 0, 0};
  std::vector<std::complex<float>> buffer(size);
  for (size_t at = 0; at + size <= std::max(n, size); at += hop) {
    for (size_t i = 0; i < size; i++)
      buffer[i] = at + i < n ? m[at + i] * hann[i] : 0.f;
    fft(buffer);
    double energy = 0, weighted = 0, f = 0;
    std::vector<float> magnitude(size / 2 + 1);
    for (size_t k = 1; k <= size / 2; k++) {
      float mag = std::abs(buffer[k]) / float(size / 4); // A full-scale sine peaks near 1
      magnitude[k] = mag;
      double power = double(mag) * mag, hz = double(k) * audioRate / size;
      energy += power, weighted += power * hz;
      bands[hz < 250 ? 0 : hz < 4000 ? 1 : 2] += power;
      float lg = std::log1p(100 * mag);
      f += std::max(0.f, lg - previous[k]);
      previous[k] = lg;
    }
    flux.push_back(f);
    frameEnergy.push_back(energy);
    frameCentroid.push_back(energy > 0 ? weighted / energy : 0);
    // Flatness (noise vs tone) over the band that holds 95% of the energy.
    double flatness = 0;
    if (energy > 0) {
      double acc = 0, logSum = 0, linear = 0;
      size_t count = 0;
      for (size_t k = 1; k <= size / 2; k++) {
        double power = double(magnitude[k]) * magnitude[k];
        logSum += std::log(power + 1e-14), linear += power, count++;
        acc += power;
        if (acc >= .95 * energy && count >= 8)
          break;
      }
      flatness = std::exp(logSum / double(count)) / (linear / double(count) + 1e-14);
    }
    frameFlatness.push_back(flatness);
    if (energy > 1e-6) {
      centroidSum += weighted, weightSum += energy;
      double acc = 0;
      for (size_t k = 1; k <= size / 2; k++) {
        acc += double(magnitude[k]) * magnitude[k];
        if (acc >= .85 * energy) {
          rolloffSum += double(k) * audioRate / size * energy;
          break;
        }
      }
    }
    if (spectrogram)
      for (int y = 0; y < height; y++) {
        double hz = 40 * std::pow(20000.0 / 40, 1 - double(y) / (height - 1));
        size_t k = std::clamp(size_t(hz * size / audioRate), size_t(1), size / 2);
        columns.push_back(float(decibels(magnitude[k])));
      }
    if (at + size >= n)
      break;
  }
  double centroid = weightSum > 0 ? centroidSum / weightSum : 0;
  double rolloff = weightSum > 0 ? rolloffSum / weightSum : 0;
  double flatSum = 0, flatWeight = 0,
         maxEnergy = *std::max_element(frameEnergy.begin(), frameEnergy.end());
  for (size_t i = 0; i < frameEnergy.size(); i++)
    if (frameEnergy[i] > maxEnergy * 1e-3)
      flatSum += frameFlatness[i] * frameEnergy[i], flatWeight += frameEnergy[i];
  double flatness = flatWeight > 0 ? flatSum / flatWeight : 0;
  double bandTotal = bands[0] + bands[1] + bands[2] + 1e-12;
  // Onsets: spectral flux peaks above a moving median.
  std::vector<double> onsets;
  size_t lastOnset = 0;
  bool anyOnset = false;
  double maxFlux = flux.empty() ? 0 : *std::max_element(flux.begin(), flux.end());
  for (size_t k = 1; k + 1 < flux.size(); k++) {
    std::vector<double> near(flux.begin() + long(k > 8 ? k - 8 : 0),
                             flux.begin() + long(std::min(flux.size(), k + 9)));
    std::nth_element(near.begin(), near.begin() + long(near.size() / 2), near.end());
    double threshold = std::max(near[near.size() / 2] * 2, .25 * maxFlux);
    if (flux[k] > threshold && flux[k] >= flux[k - 1] && flux[k] >= flux[k + 1] &&
        frameEnergy[k] > maxEnergy * 1e-3 && (!anyOnset || k - lastOnset >= 5)) {
      if (onsets.size() < 64)
        onsets.push_back(round2(double(k * hop) / audioRate));
      lastOnset = k, anyOnset = true;
    }
  }
  // Tempo from regular onsets.
  std::optional<double> bpm;
  if (onsets.size() >= 4) {
    std::vector<double> gaps;
    for (size_t i = 1; i < onsets.size(); i++)
      gaps.push_back(onsets[i] - onsets[i - 1]);
    auto sorted = gaps;
    std::sort(sorted.begin(), sorted.end());
    double median = sorted[sorted.size() / 2], mean = 0, var = 0;
    for (double g : gaps)
      mean += g;
    mean /= double(gaps.size());
    for (double g : gaps)
      var += (g - mean) * (g - mean);
    if (median >= .2 && std::sqrt(var / double(gaps.size())) / mean < .3) {
      double b = 60 / median;
      while (b < 60)
        b *= 2;
      while (b > 200)
        b /= 2;
      bpm = std::round(b);
    }
  }
  // Pitch by autocorrelation around the loudest 20 ms window.
  std::optional<double> pitch;
  {
    size_t centre = loudest * window + window / 2;
    size_t a = centre > size / 2 ? centre - size / 2 : 0, b = std::min(n, a + size);
    if (b - a >= 1200) {
      size_t lo = audioRate / 2000, hi = std::min(size_t(audioRate / 50), (b - a) / 2);
      std::vector<double> r(hi + 2, 0);
      double best = 0;
      for (size_t l = lo; l <= hi + 1; l++) {
        double s = 0, e1 = 0, e2 = 0;
        for (size_t i = a; i + l < b; i++)
          s += m[i] * m[i + l], e1 += m[i] * m[i], e2 += m[i + l] * m[i + l];
        r[l] = s / std::sqrt(e1 * e2 + 1e-12);
        if (l <= hi)
          best = std::max(best, r[l]);
      }
      // The first strong peak is the period (later ones are its multiples).
      for (size_t l = lo + 1; l <= hi && best > .9; l++)
        if (r[l] >= .92 * best && r[l] >= r[l - 1] && r[l] >= r[l + 1]) {
          double d = r[l - 1] - 2 * r[l] + r[l + 1];
          double shift = std::abs(d) > 1e-12 ? .5 * (r[l - 1] - r[l + 1]) / d : 0;
          pitch = double(audioRate) / (double(l) + shift);
          break;
        }
    }
  }
  // Words.
  if (flatness > .3)
    pitch.reset(); // Noise has no meaningful pitch
  // Pitch movement: brightness of the first and last thirds of the audible frames.
  std::string movement;
  {
    std::vector<size_t> audible;
    for (size_t i = 0; i < frameEnergy.size(); i++)
      if (frameEnergy[i] > maxEnergy * 1e-3)
        audible.push_back(i);
    if (audible.size() >= 6) {
      auto average = [&](size_t from, size_t to) {
        double c = 0, e = 0;
        for (size_t k = from; k < to; k++)
          c += frameCentroid[audible[k]] * frameEnergy[audible[k]], e += frameEnergy[audible[k]];
        return e > 0 ? c / e : 0;
      };
      double early = average(0, audible.size() / 3),
             late = average(audible.size() - audible.size() / 3, audible.size());
      if (early > 0 && late > early * 1.7)
        movement = "rising";
      else if (late > 0 && late < early / 1.7)
        movement = "falling";
    }
  }
  std::string category, words;
  double low = bands[0] / bandTotal, high = bands[2] / bandTotal;
  bool shortSound = activeSeconds < .7;
  if (shortSound && attack <= .03 && decay < .4 &&
      (flatness > .15 || (movement == "falling" && low > .4)))
    category = low > .5 ? "thump / impact" : "impact / hit";
  else if (!sustained && decay > .4 && low > .55 && activeSeconds > .5 && flatness > .04)
    category = "explosion / rumble";
  else if (flatness > .38 && activeSeconds > 1.5 && (sustained || decay > 1.5))
    category = centroid > 2500 ? "hiss / rain-like noise" : "wind / rumble-like noise";
  else if (flatness > .3 && !sustained && attack < .2)
    category = low > .4 ? "rumble / crash" : "noise burst (splash, crash, whoosh)";
  else if (!movement.empty() && activeSeconds < 1.5)
    category =
        movement == "rising" ? "rising sweep (jump, power-up)" : "falling sweep (laser, drop)";
  else if (flatness < .15 && pitch)
    category =
        bpm ? "music-like (tonal, regular beats)" : (shortSound ? "tone / beep" : "tone / melody");
  else if (bpm)
    category = "rhythmic";
  else if (activeSeconds > 1.5 && flatness > .2)
    category = "steady buzz / hum (engine, machine)";
  else if (!shortSound && onsets.size() >= 3 && centroid > 400 && centroid < 3500 && flatness < .3)
    category = "speech-like or complex (unverified)";
  else
    category = flatness < .1 ? "tonal mixture (chord, buzz, wobble)" : "mixed";
  auto brightness = centroid < 400    ? "deep"
                    : centroid < 1200 ? "warm"
                    : centroid < 3500 ? "bright"
                                      : "very bright";
  words = std::string(shortSound  ? "short"
                      : sustained ? "sustained"
                                  : "long") +
          ", " + brightness + " " + category;
  words += "; attack " + std::to_string(int(attack * 1000)) + " ms";
  words += sustained ? ", no clear decay" : ", decays in " + fmt(round2(decay)) + " s";
  if (pitch)
    words +=
        "; pitch about " + std::to_string(int(std::lround(*pitch))) + " Hz (" + note(*pitch) + ")";
  if (bpm)
    words += "; about " + std::to_string(int(*bpm)) + " BPM";
  words += "; peak " + fmt(round2(decibels(peak))) + " dBFS";
  out.update(
      {{"category", category},
       {"description", words},
       {"peak_db", round2(decibels(peak))},
       {"rms_db", round2(decibels(std::sqrt(sum2 / double(n))))},
       {"active_seconds", round2(activeSeconds)},
       {"silence", round2(double(quiet) / double(level.size()))},
       {"attack_ms", int(attack * 1000)},
       {"decay_seconds", sustained ? Json() : Json(round2(decay))},
       {"brightness_hz", int(centroid)},
       {"rolloff_hz", int(rolloff)},
       {"noisiness", round2(flatness)},
       {"bands",
        {{"low", round2(low)}, {"mid", round2(bands[1] / bandTotal)}, {"high", round2(high)}}},
       {"onsets", onsets},
       {"envelope", envelope}});
  if (pitch)
    out["pitch_hz"] = int(std::lround(*pitch)), out["note"] = note(*pitch);
  if (!movement.empty())
    out["pitch_movement"] = movement;
  if (bpm)
    out["tempo_bpm"] = *bpm;
  if (channels > 1)
    out["balance_db"] =
        round2(decibels(std::sqrt(right2 / double(n))) - decibels(std::sqrt(left2 / double(n))));
  if (total > n)
    out["analysed_seconds"] = 120;
  if (spectrogram) {
    size_t framesCount = columns.size() / size_t(height);
    spectrogram->assign(size_t(width) * size_t(height) * 4, 255);
    for (int x = 0; x < width; x++) {
      size_t frame =
          framesCount <= 1 ? 0 : size_t(x) * (framesCount - 1) / size_t(std::max(1, width - 1));
      for (int y = 0; y < height; y++) {
        float d = framesCount ? columns[frame * size_t(height) + size_t(y)] : -120;
        float v = std::clamp((d + 90) / 90, 0.f, 1.f); // -90..0 dB: dark purple to yellow
        auto *p = spectrogram->data() + (size_t(y) * size_t(width) + size_t(x)) * 4;
        p[0] = uint8_t(255 * std::clamp(v * 1.6f - .1f, 0.f, 1.f));
        p[1] = uint8_t(255 * std::clamp(v * v * 1.1f, 0.f, 1.f));
        p[2] = uint8_t(255 * std::clamp(.35f + .9f * v - 1.4f * v * v, 0.f, 1.f));
        p[3] = 255;
      }
    }
  }
  return out;
}

// ------------------------------------------------------------------ playback

namespace {
void playback(ma_device *device, void *output, const void *, ma_uint32 frames) {
  static_cast<AudioPlayer *>(device->pUserData)->render(static_cast<float *>(output), frames);
}
} // namespace

AudioPlayer::AudioPlayer() {
  auto *d = new ma_device;
  auto config = ma_device_config_init(ma_device_type_playback);
  config.playback.format = ma_format_f32;
  config.playback.channels = 2;
  config.sampleRate = audioRate;
  config.dataCallback = playback;
  config.pUserData = this;
  if (ma_device_init(nullptr, &config, d) != MA_SUCCESS) {
    delete d;
    return;
  }
  if (ma_device_start(d) != MA_SUCCESS) {
    ma_device_uninit(d);
    delete d;
    return;
  }
  device = d;
}

AudioPlayer::~AudioPlayer() {
  if (device) {
    ma_device_uninit(static_cast<ma_device *>(device));
    delete static_cast<ma_device *>(device);
  }
}

void AudioPlayer::update(const World &world) {
  std::lock_guard guard(lock);
  double t = world.tick / 60.0;
  if (worldTime < 0 || std::abs(t - clock) > .25)
    clock = t; // Jumps (undo, restore) resynchronise playback
  worldTime = t;
  frame.ear = listener(world);
  frame.voices = voices(world);
}

void AudioPlayer::render(float *out, unsigned frames) {
  std::lock_guard guard(lock);
  std::fill(out, out + size_t(frames) * 2, 0.f);
  if (worldTime < 0)
    return;
  AudioFrame now = frame;
  now.time = clock;
  auto mixed = mix({now}, clock, clock + double(frames) / audioRate);
  std::copy_n(mixed.begin(), std::min(mixed.size(), size_t(frames) * 2), out);
  clock += double(frames) / audioRate;
}
} // namespace rylvo
