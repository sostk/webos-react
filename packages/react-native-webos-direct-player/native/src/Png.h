// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace direct {

// palette (256 ARGB colours): a byte a pixel; or null: RGBA
std::vector<uint8_t> png(const uint8_t* pixels, ptrdiff_t stride, int width, int height, const uint32_t* palette);
// A picture as a file JS can show: its file:// URI, or ''
std::string writePicture(const std::vector<uint8_t>& png);
void removePicture(const std::string& uri);

// What JS shows over the picture
struct Screen {
  struct Picture {
    std::string uri;
    int x, y, width, height; // on the canvas
  };
  int width = 0, height = 0; // the canvas
  std::vector<Picture> pictures;
};

} // namespace direct
