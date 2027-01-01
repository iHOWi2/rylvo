#pragma once
#include "world.hpp"
#include <memory>
#include <mutex>

namespace rylvo {
constexpr int audioRate = 48000; // Every clip is resampled to 48 kHz

// Decoded or synthesized audio: 16-bit samples, 1 or 2 interleaved channels at 48 kHz.
struct AudioClip {
  int channels = 1;
  std::vector<int16_t> samples;
  double seconds() const { return double(samples.size() / size_t(channels)) / audioRate; }
  size_t bytes() const { return samples.size() * sizeof(int16_t); }
};
// WAV, MP3, FLAC or OGG Vorbis, up to 10 minutes.
std::shared_ptr<const AudioClip> loadAudio(const std::filesystem::path &file);
// A synthesized sound: preset and/or layers (see docs/audio.md). Validates spec.
std::shared_ptr<const AudioClip> synthesize(const Json &spec, const std::string &path);
void checkSynth(const Json &spec, const std::string &path);
Json synthPresets();

// One sound source at one moment, as the mixer sees it.
struct Voice {
  std::string id;
  std::shared_ptr<const AudioClip> clip;
  double start = 0, end = 1e300;
  float volume = 1, pitch = 1, range = 50;
  bool loop = false, spatial = true;
  Vec position;
};
struct Ear {
  Vec position, right{1, 0, 0}, forward{0, 0, -1};
};
struct AudioFrame {
  double time = 0;
  Ear ear;
  std::vector<Voice> voices;
};
Ear listener(const World &world);
std::vector<Voice> voices(const World &world);
// Stereo, interleaved, 48 kHz samples from start to end seconds; gains follow the frames.
std::vector<float> mix(const std::vector<AudioFrame> &frames, double start, double end);
// Left/right gain of a voice at the ear (volume, distance and direction).
std::pair<float, float> gains(const Voice &v, const Ear &ear);
// 16-bit stereo WAV file contents.
std::vector<uint8_t> wavFile(const std::vector<float> &stereo);

// What a sound sounds like, in words and numbers; optional spectrogram (RGBA, w x h).
Json analyze(const std::vector<float> &samples, int channels,
             std::vector<uint8_t> *spectrogram = nullptr, int width = 256, int height = 96);
std::vector<float> toFloat(const AudioClip &clip);

// Real-time playback for the desktop viewer; silently inactive without an audio device.
class AudioPlayer {
public:
  AudioPlayer();
  ~AudioPlayer();
  bool active() const { return device != nullptr; }
  void update(const World &world); // Sources and listener at the world's current time
  void render(float *out, unsigned frames);

private:
  void *device = nullptr;
  std::mutex lock;
  AudioFrame frame;
  double clock = 0;      // Playback time in seconds
  double worldTime = -1; // Time of the last update
};
} // namespace rylvo
