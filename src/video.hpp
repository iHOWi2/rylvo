#pragma once
#include "world.hpp"
#include <filesystem>
#include <memory>
#include <vector>

namespace rylvo {
// How a recording is encoded, resolved from a record request.
struct VideoFormat {
  std::string codec;   // h264, h265, av1, vp9, prores or png (numbered frames in a folder)
  std::string quality; // draft, standard, high, lossless or crf
  int crf = 0, bitDepth = 8;
  std::vector<std::string> arguments; // ffmpeg output options
  Json describe() const;
};
// Validates codec, quality, bit_depth and the container implied by file's extension.
VideoFormat videoFormat(const Json &request, const std::filesystem::path &file, int width,
                        int height);

// An ffmpeg process fed raw RGBA frames through a pipe. Output goes to a temporary
// sibling and is renamed over the target only when finish() succeeds. Destroying an
// unfinished encoder aborts: ffmpeg is stopped and only the temporary file is removed,
// so an existing target survives any failure byte for byte.
class Encoder {
public:
  Encoder(const std::filesystem::path &file, int width, int height, double fps,
          const VideoFormat &format);
  ~Encoder();
  void write(const std::vector<unsigned char> &rgba); // Bottom row first
  // Commit: waits for ffmpeg, adds the audio track if given (a WAV file), then replaces the
  // target.
  void finish(const std::filesystem::path &audio = {});
  void abort() noexcept; // Discard this attempt; the target is left as it was

private:
  void stop(bool commit, const std::filesystem::path &audio = {});
  struct Impl;
  std::unique_ptr<Impl> impl;
};

// Averages factor x factor blocks in linear light.
void downsample(const std::vector<unsigned char> &in, int width, int height, int factor,
                std::vector<unsigned char> &out);
} // namespace rylvo
