// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace direct {

constexpr int64_t kNone = INT64_MIN; // no time; times are microseconds from the media's start

enum class Kind { Video, Audio };

struct Packet {
  Kind kind = Kind::Video;
  int64_t pts = 0;
  bool key = false;
  std::vector<uint8_t> data;
};

// What the decoder is told; codec names are LG's
struct VideoFormat {
  std::string codec;
  int width = 0, height = 0;
  int rateNum = 0, rateDen = 1; // pictures a second
  int dolbyVision = -1;         // profile
  std::string hdr;              // LG's setHdrInfo message, for HDR10 and HLG
};
struct AudioFormat {
  std::string codec;
  int channels = 0, rate = 0;
  bool atmos = false;
};
struct Format {
  VideoFormat video;
  std::optional<AudioFormat> audio;
};

struct Track {
  int stream = 0;
  std::string type, codec, language, title; // type: video, audio, text
  bool isDefault = false, shown = true;
  int width = 0, height = 0, channels = 0;
  double frameRate = 0;
};

// What the TV can show (asked by JS)
struct TvInfo {
  bool dolbyVision = false, atmos = false, uhd = false;
};

} // namespace direct
