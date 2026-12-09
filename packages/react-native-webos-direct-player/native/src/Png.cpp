// SPDX-License-Identifier: MIT
#include "Png.h"

#include <unistd.h>
#include <zlib.h>

#include <atomic>
#include <cstdio>

namespace direct {
namespace {

void number(std::vector<uint8_t>& out, uint32_t n) {
  for (int s = 24; s >= 0; s -= 8) out.push_back(uint8_t(n >> s));
}

void chunk(std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& data) {
  number(out, uint32_t(data.size()));
  const size_t at = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), data.begin(), data.end());
  number(out, uint32_t(crc32(0, out.data() + at, uInt(data.size() + 4))));
}

} // namespace

std::vector<uint8_t> png(const uint8_t* pixels, ptrdiff_t stride, int width, int height, const uint32_t* palette) {
  std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'}, part;
  number(part, uint32_t(width));
  number(part, uint32_t(height));
  for (int v : {8, palette ? 3 : 6, 0, 0, 0}) part.push_back(uint8_t(v));
  chunk(out, "IHDR", part);
  if (palette) {
    part.clear();
    for (int i = 0; i < 256; ++i)
      for (int s : {16, 8, 0}) part.push_back(uint8_t(palette[i] >> s));
    chunk(out, "PLTE", part);
    part.clear();
    for (int i = 0; i < 256; ++i) part.push_back(uint8_t(palette[i] >> 24));
    chunk(out, "tRNS", part);
  }
  const size_t row = size_t(width) * (palette ? 1 : 4);
  std::vector<uint8_t> rows;
  rows.reserve((row + 1) * size_t(height));
  for (int y = 0; y < height; ++y) {
    rows.push_back(0); // not filtered
    rows.insert(rows.end(), pixels + y * stride, pixels + y * stride + row);
  }
  uLongf size = compressBound(uLong(rows.size()));
  part.resize(size);
  if (compress2(part.data(), &size, rows.data(), uLong(rows.size()), 1) != Z_OK) return {};
  part.resize(size);
  chunk(out, "IDAT", part);
  chunk(out, "IEND", {});
  return out;
}

std::string writePicture(const std::vector<uint8_t>& data) {
  static std::atomic<unsigned> count{0};
  const std::string path = "/tmp/direct-subtitle-" + std::to_string(getpid()) + "-" + std::to_string(++count) + ".png";
  FILE* f = data.empty() ? nullptr : std::fopen(path.c_str(), "wb");
  if (!f) return {};
  const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
  if (std::fclose(f) == 0 && ok) return "file://" + path;
  unlink(path.c_str());
  return {};
}

void removePicture(const std::string& uri) {
  if (!uri.empty()) unlink(uri.c_str() + 7);
}

} // namespace direct
