// SPDX-License-Identifier: MIT
//
// H.264 and HEVC as the decoder wants them (start codes, parameter sets with each key picture), from
// files that keep them as length-prefixed units; and Dolby Vision profile 7 made into 8.1 on the way.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace direct {

class NalStream {
 public:
  NalStream() = default;
  NalStream(bool hevc, const uint8_t* config, size_t size); // avcC / hvcC, or start codes already
  void convertDolbyVision() { convert_ = true; }
  static bool canConvert(); // else profile 7 plays as its HDR10 base layer
  std::vector<uint8_t> packet(const uint8_t* data, size_t size, bool key);

 private:
  void unit(std::vector<uint8_t>& out, const uint8_t* nal, size_t size);
  bool hevc_ = false, convert_ = false;
  int lengthSize_ = 0; // 0: start codes
  std::vector<uint8_t> sets_;
};

} // namespace direct
