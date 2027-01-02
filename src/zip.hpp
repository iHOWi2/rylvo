#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace rylvo {
uint32_t crc32(const uint8_t *data, size_t size, uint32_t crc = 0);
// A minimal ZIP writer: stored (uncompressed) entries with fixed timestamps, so the same
// input always gives the same archive. Entries can be aligned (APKs need 4-byte alignment).
class ZipWriter {
public:
  explicit ZipWriter(const std::filesystem::path &file);
  void add(const std::string &name, const std::vector<uint8_t> &data, int align = 4);
  // Copies an entry from another archive byte for byte (compressed or not).
  void raw(const std::string &name, uint16_t method, uint32_t crc, uint32_t compressed,
           uint32_t size, const uint8_t *data, int align = 4);
  void finish();

private:
  struct Entry {
    std::string name;
    uint16_t method;
    uint32_t crc, compressed, size, offset;
  };
  std::ofstream out;
  std::vector<Entry> entries;
  uint64_t position = 0;
  void write(const void *data, size_t size);
  void put16(uint16_t v);
  void put32(uint32_t v);
  void header(const std::string &name, uint16_t method, uint32_t crc, uint32_t compressed,
              uint32_t size, int align);
};
// Entries of a ZIP archive (central directory), with their raw data.
struct ZipEntry {
  std::string name;
  uint16_t method = 0;
  uint32_t crc = 0, compressed = 0, size = 0;
  std::vector<uint8_t> data; // As stored (compressed if method != 0)
};
std::vector<ZipEntry> readZip(const std::filesystem::path &file);
} // namespace rylvo
