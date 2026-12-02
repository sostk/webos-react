// JPEG decoding with the TV's own libjpeg, opened at runtime: the fallback for JPEGs stb_image
// can't decode (e.g. some progressive files: "bad huffman code" in stb_image 2.34). webOS ships
// libjpeg.so.62 (jpeg6b ABI; libjpeg-turbo 2.0 on webOS 6.5) or libjpeg.so.8; both are tried, each
// with the struct layout of its ABI (third_party/jpeg, compiled twice).
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace rnwebos {

struct JpegImage {
  std::vector<uint8_t> rgba;  // width x height, alpha 255
  int width = 0, height = 0;  // as decoded: libjpeg may scale down by 1/2..1/8 (see minSize)
  int sourceWidth = 0, sourceHeight = 0;
  std::string error;
};

// minSize(sourceWidth, sourceHeight, &w, &h): the decoded image may be scaled down but stays at
// least w x h. False with `error` set if no libjpeg is available or it failed.
using JpegMinSize = std::function<void(int, int, int&, int&)>;
bool decodeJpegWithSystemLib(const uint8_t* data, size_t size, const JpegMinSize& minSize, JpegImage& out);

namespace jpeg62 { enum class Result { Unavailable, Ok, Failed }; Result decode(const uint8_t*, size_t, const JpegMinSize&, JpegImage&); }
namespace jpeg80 { enum class Result { Unavailable, Ok, Failed }; Result decode(const uint8_t*, size_t, const JpegMinSize&, JpegImage&); }

} // namespace rnwebos
