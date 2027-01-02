#include "zip.hpp"
#include "world.hpp"
#include <array>
#include <cstring>

namespace rylvo {
uint32_t crc32(const uint8_t *data, size_t size, uint32_t crc) {
  static const auto table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++)
        c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  crc = ~crc;
  for (size_t i = 0; i < size; i++)
    crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
  return ~crc;
}

ZipWriter::ZipWriter(const std::filesystem::path &file) : out(file, std::ios::binary) {
  if (!out)
    throw Error("io_error", "cannot write " + file.string());
}
void ZipWriter::write(const void *data, size_t size) {
  out.write(static_cast<const char *>(data), std::streamsize(size));
  position += size;
}
void ZipWriter::put16(uint16_t v) {
  uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)};
  write(b, 2);
}
void ZipWriter::put32(uint32_t v) {
  uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
  write(b, 4);
}
void ZipWriter::header(const std::string &name, uint16_t method, uint32_t crc, uint32_t compressed,
                       uint32_t size, int align) {
  if (name.size() > 0xffff)
    throw Error("limit", "archive entry name too long: " + name);
  if (position > 0xffffffffull - compressed - 1024)
    throw Error("limit", "archives are limited to 4 GiB");
  // Pad the extra field so stored data starts on an aligned offset (like zipalign).
  size_t start = position + 30 + name.size();
  uint16_t pad =
      method == 0 && align > 1 ? uint16_t((align - start % size_t(align)) % size_t(align)) : 0;
  entries.push_back({name, method, crc, compressed, size, uint32_t(position)});
  put32(0x04034b50);
  put16(20), put16(0x0800), put16(method), put16(0), put16(0x21); // UTF-8 names; 1980-01-01
  put32(crc), put32(compressed), put32(size);
  put16(uint16_t(name.size())), put16(pad);
  write(name.data(), name.size());
  std::vector<uint8_t> zeros(pad, 0);
  write(zeros.data(), zeros.size());
}
void ZipWriter::add(const std::string &name, const std::vector<uint8_t> &data, int align) {
  if (data.size() > 0xffffffffull)
    throw Error("limit", name + ": entries are limited to 4 GiB");
  uint32_t crc = crc32(data.data(), data.size());
  header(name, 0, crc, uint32_t(data.size()), uint32_t(data.size()), align);
  write(data.data(), data.size());
}
void ZipWriter::raw(const std::string &name, uint16_t method, uint32_t crc, uint32_t compressed,
                    uint32_t size, const uint8_t *data, int align) {
  header(name, method, crc, compressed, size, align);
  write(data, compressed);
}
void ZipWriter::finish() {
  uint64_t directory = position;
  for (const auto &e : entries) {
    put32(0x02014b50);
    put16(20), put16(20), put16(0x0800), put16(e.method), put16(0), put16(0x21);
    put32(e.crc), put32(e.compressed), put32(e.size);
    put16(uint16_t(e.name.size())), put16(0), put16(0), put16(0), put16(0);
    put32(0), put32(e.offset);
    write(e.name.data(), e.name.size());
  }
  uint64_t size = position - directory;
  if (entries.size() > 0xffff)
    throw Error("limit", "archives are limited to 65535 files");
  put32(0x06054b50);
  put16(0), put16(0), put16(uint16_t(entries.size())), put16(uint16_t(entries.size()));
  put32(uint32_t(size)), put32(uint32_t(directory)), put16(0);
  out.close();
  if (!out)
    throw Error("io_error", "cannot finish the archive");
}

std::vector<ZipEntry> readZip(const std::filesystem::path &file) {
  std::ifstream in(file, std::ios::binary);
  if (!in)
    throw Error("not_found", "missing file " + file.string());
  std::vector<uint8_t> z((std::istreambuf_iterator<char>(in)), {});
  auto bad = [&] { throw Error("asset_error", file.string() + ": not a ZIP archive"); };
  auto u16 = [&](size_t at) {
    if (at + 2 > z.size())
      bad();
    return uint16_t(z[at] | z[at + 1] << 8);
  };
  auto u32 = [&](size_t at) {
    if (at + 4 > z.size())
      bad();
    return uint32_t(z[at] | z[at + 1] << 8 | z[at + 2] << 16 | uint32_t(z[at + 3]) << 24);
  };
  if (z.size() < 22)
    bad();
  size_t end = z.size() - 22;
  while (u32(end) != 0x06054b50) {
    if (end == 0 || z.size() - end > 22 + 0xffff)
      bad();
    end--;
  }
  size_t count = u16(end + 10), at = u32(end + 16);
  std::vector<ZipEntry> out;
  for (size_t i = 0; i < count; i++) {
    if (u32(at) != 0x02014b50)
      bad();
    ZipEntry e;
    e.method = u16(at + 10), e.crc = u32(at + 16), e.compressed = u32(at + 20),
    e.size = u32(at + 24);
    size_t nameLength = u16(at + 28), extra = u16(at + 30), comment = u16(at + 32);
    size_t local = u32(at + 42);
    if (at + 46 + nameLength > z.size())
      bad();
    e.name.assign(reinterpret_cast<const char *>(&z[at + 46]), nameLength);
    if (u32(local) != 0x04034b50)
      bad();
    size_t data = local + 30 + u16(local + 26) + u16(local + 28);
    if (data + e.compressed > z.size())
      bad();
    e.data.assign(z.begin() + long(data), z.begin() + long(data + e.compressed));
    out.push_back(std::move(e));
    at += 46 + nameLength + extra + comment;
  }
  return out;
}
} // namespace rylvo
