#include "ImageCache.h"
#include "JpegDecoder.h"
#include <react/http/IHttpClient.h>
#include <folly/io/IOBuf.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#include <stb_image.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <thread>

namespace rnwebos {

static constexpr int kMaxTextureSide = 2048; // UI is 1080p; bigger images are downsampled

// A load decoded for box a also serves box b (0x0 = full size).
static bool covers(int aw, int ah, int bw, int bh) {
  if (aw == 0) return true;
  if (bw == 0) return false;
  return bw <= aw && bh <= ah;
}

const ImageTexture& ImageCache::get(const std::string& uri, int boxW, int boxH, bool shown) {
  if (boxW > 0) { // headroom (a focused card zooms ~10%), rounded so small changes reuse the load
    boxW = (boxW * 5 / 4 + 63) / 64 * 64;
    boxH = (boxH * 5 / 4 + 63) / 64 * 64;
  }
  auto it = entries_.find(uri);
  if (it == entries_.end()) {
    it = entries_.emplace(uri, ImageTexture{}).first;
    it->second.boxW = boxW;
    it->second.boxH = boxH;
    startLoad(uri, it->second);
  } else if (auto& e = it->second; !covers(e.boxW, e.boxH, boxW, boxH) && e.state == ImageTexture::State::Ready &&
                                    !e.reloading && (e.width < e.sourceWidth || e.height < e.sourceHeight)) {
    // drawn bigger than it was decoded for: decode again for the larger box (full size if either is)
    e.boxW = boxW == 0 ? 0 : std::max(e.boxW, boxW);
    e.boxH = boxW == 0 ? 0 : std::max(e.boxH, boxH);
    e.reloading = true;
    startLoad(uri, e);
  }
  if (shown) it->second.usedPass = pass_;
  if (auto p = lruPos_.find(uri); p != lruPos_.end()) lru_.erase(p->second);
  lru_.push_front(uri);
  lruPos_[uri] = lru_.begin();
  return it->second;
}

void ImageCache::decode(std::shared_ptr<std::mutex> m, std::shared_ptr<std::vector<Decoded>> out,
                        std::string uri, uint64_t loadId, int boxW, int boxH, std::string bytes) {
  Decoded d;
  d.uri = std::move(uri);
  d.loadId = loadId;
  // The smallest size that still covers the box (any resizeMode then draws it at most 1:1), and
  // fits a texture; never larger than the image.
  auto target = [boxW, boxH](int w, int h, int& tw, int& th) {
    double s = 1.0;
    if (boxW > 0 && boxH > 0) s = std::min(1.0, std::max(double(boxW) / w, double(boxH) / h));
    s = std::min(s, double(kMaxTextureSide) / std::max(w, h));
    tw = std::max(1, int(std::ceil(w * s)));
    th = std::max(1, int(std::ceil(h * s)));
  };
  int w = 0, h = 0, n = 0;
  stbi_uc* px = bytes.empty() ? nullptr
      : stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), int(bytes.size()), &w, &h, &n, 4);
  JpegImage jpeg; // stb_image can't decode some JPEGs: the TV's libjpeg can
  if (!px && bytes.size() > 2 && uint8_t(bytes[0]) == 0xFF && uint8_t(bytes[1]) == 0xD8) {
    std::string stbError = stbi_failure_reason();
    if (decodeJpegWithSystemLib(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), target, jpeg)) {
      px = jpeg.rgba.data();
      w = jpeg.width;
      h = jpeg.height;
    } else {
      jpeg.error = stbError + "; " + jpeg.error;
    }
  }
  if (!px) {
    d.error = bytes.empty() ? "empty response" : !jpeg.error.empty() ? jpeg.error : stbi_failure_reason();
  } else {
    bytes.clear();
    bytes.shrink_to_fit();
    // px is w x h; the image itself may be bigger (libjpeg scaled it while decoding)
    d.sourceWidth = jpeg.sourceWidth ? jpeg.sourceWidth : w;
    d.sourceHeight = jpeg.sourceHeight ? jpeg.sourceHeight : h;
    target(d.sourceWidth, d.sourceHeight, d.width, d.height);
    d.width = std::min(d.width, w);
    d.height = std::min(d.height, h);
    d.rgba.resize(size_t(d.width) * d.height * 4);
    // area average of the source pixels under each output pixel, premultiplied
    for (int y = 0; y < d.height; ++y) {
      int y0 = int(int64_t(y) * h / d.height), y1 = std::max(y0 + 1, int(int64_t(y + 1) * h / d.height));
      for (int x = 0; x < d.width; ++x) {
        int x0 = int(int64_t(x) * w / d.width), x1 = std::max(x0 + 1, int(int64_t(x + 1) * w / d.width));
        uint64_t acc[4] = {0, 0, 0, 0};
        for (int sy = y0; sy < y1; ++sy) {
          const stbi_uc* p = px + (size_t(sy) * w + x0) * 4;
          for (int sx = x0; sx < x1; ++sx, p += 4) {
            acc[0] += p[0] * p[3]; acc[1] += p[1] * p[3]; acc[2] += p[2] * p[3]; acc[3] += p[3];
          }
        }
        uint64_t cnt = uint64_t(y1 - y0) * (x1 - x0);
        uint8_t* o = &d.rgba[(size_t(y) * d.width + x) * 4];
        for (int c = 0; c < 3; ++c) o[c] = uint8_t(acc[c] / (cnt * 255));
        o[3] = uint8_t(acc[3] / cnt);
      }
    }
    if (jpeg.rgba.empty()) stbi_image_free(px);
  }
  std::lock_guard lock(*m);
  out->push_back(std::move(d));
}

namespace {
// a data: URI's bytes ("data:image/png;base64,...", or percent-encoded without ";base64")
std::string dataUriBytes(const std::string& uri) {
  const size_t comma = uri.find(',');
  if (comma == std::string::npos) return {};
  const bool b64 = comma >= 12 && uri.compare(comma - 7, 7, ";base64") == 0;
  std::string out;
  if (b64) {
    out.reserve((uri.size() - comma) * 3 / 4);
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = comma + 1; i < uri.size(); ++i) {
      const char c = uri[i];
      int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52
            : c == '+' || c == '-' ? 62 : c == '/' || c == '_' ? 63 : -1;
      if (v < 0) continue; // padding, line breaks
      acc = (acc << 6) | uint32_t(v);
      if ((bits += 6) >= 8) out.push_back(char((acc >> (bits -= 8)) & 0xff));
    }
  } else {
    for (size_t i = comma + 1; i < uri.size(); ++i) {
      if (uri[i] == '%' && i + 2 < uri.size()) {
        const char hex[3] = {uri[i + 1], uri[i + 2], 0};
        out.push_back(char(std::strtol(hex, nullptr, 16)));
        i += 2;
      } else {
        out.push_back(uri[i]);
      }
    }
  }
  return out;
}
} // namespace

void ImageCache::startLoad(const std::string& uri, ImageTexture& e) {
  auto m = readyMutex_;
  auto out = ready_;
  const uint64_t id = e.loadId = ++nextLoadId_;
  const int bw = e.boxW, bh = e.boxH;
  if (uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0) {
    static auto client = facebook::react::getHttpClientFactory()();
    auto body = std::make_shared<std::string>();
    auto status = std::make_shared<uint16_t>(0);
    facebook::react::http::NetworkCallbacks cb;
    cb.onResponse = [status](uint16_t code, facebook::react::http::Headers) { *status = code; };
    cb.onBody = [body](std::unique_ptr<folly::IOBuf> buf) {
      for (auto& r : *buf) body->append(reinterpret_cast<const char*>(r.data()), r.size());
    };
    cb.onResponseComplete = [m, out, uri, body, status, id, bw, bh](std::string error, bool) {
      if (!error.empty() || *status >= 400) {
        Decoded d;
        d.uri = uri;
        d.loadId = id;
        d.error = error.empty() ? "HTTP " + std::to_string(*status) : error;
        std::lock_guard lock(*m);
        out->push_back(std::move(d));
        return;
      }
      decode(m, out, uri, id, bw, bh, std::move(*body));
    };
    client->sendRequest(std::move(cb), "GET", uri, {}, {}, 30000, std::nullopt); // the token isn't kept (dropping it doesn't cancel)
    return;
  }
  if (uri.rfind("data:", 0) == 0) { // decoded off the render thread, as a file is
    std::thread([m, out, uri, id, bw, bh] { decode(m, out, uri, id, bw, bh, dataUriBytes(uri)); }).detach();
    return;
  }
  std::string path = uri.rfind("file://", 0) == 0 ? uri.substr(7) : uri;
  if (!path.empty() && path[0] != '/') path = appDir_ + "/" + path;
  std::thread([m, out, uri, path, id, bw, bh] {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    decode(m, out, uri, id, bw, bh, ss.str());
  }).detach();
}

bool ImageCache::uploadReady() {
  std::vector<Decoded> batch;
  {
    std::lock_guard lock(*readyMutex_);
    batch.swap(*ready_);
  }
  for (auto& d : batch) {
    auto it = entries_.find(d.uri);
    if (it == entries_.end() || it->second.loadId != d.loadId) continue; // dropped, or a newer load
    auto& e = it->second;
    if (e.reloading) { // a bigger decode of a Ready image: replace its texture, or keep it on failure
      e.reloading = false;
      if (!d.error.empty()) continue;
      glDeleteTextures(1, &e.texture);
      e.texture = 0;
      bytes_ -= size_t(e.width) * e.height * 4;
    }
    if (!d.error.empty()) {
      e.state = ImageTexture::State::Failed;
      e.error = d.error;
      std::fprintf(stderr, "[image] %s: %s\n", d.uri.c_str(), d.error.c_str());
      continue;
    }
    glGenTextures(1, &e.texture);
    glBindTexture(GL_TEXTURE_2D, e.texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, d.width, d.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, d.rgba.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    e.width = d.width;
    e.height = d.height;
    e.sourceWidth = d.sourceWidth;
    e.sourceHeight = d.sourceHeight;
    e.version = ++nextLoadId_;
    e.state = ImageTexture::State::Ready;
    bytes_ += size_t(d.width) * d.height * 4;
  }
  return !batch.empty();
}

// Images on screen (drawn in the last pass) and loads in flight stay, even over budget: dropping
// one that is shown only loads it again on the next paint (from the network), over and over, while
// its box stays empty. That happened under memory pressure, where the budget is a quarter or less.
void ImageCache::trim(size_t budget) {
  for (auto pos = lru_.end(); bytes_ > budget && pos != lru_.begin();) {
    --pos;
    auto it = entries_.find(*pos);
    if (it != entries_.end() && (it->second.usedPass == pass_ || it->second.state == ImageTexture::State::Loading)) continue;
    if (it != entries_.end()) {
      if (it->second.texture) {
        glDeleteTextures(1, &it->second.texture);
        bytes_ -= size_t(it->second.width) * it->second.height * 4;
      }
      entries_.erase(it);
    }
    lruPos_.erase(*pos);
    pos = lru_.erase(pos);
  }
  if ((bytes_ > budget) != overLogged_) { // once each way: what the screen holds beyond the budget
    overLogged_ = bytes_ > budget;
    std::printf("[images] %s: %zu MB of textures, budget %zu MB\n", overLogged_ ? "on screen past the budget" : "back within the budget",
                bytes_ >> 20, budget >> 20);
  }
}

} // namespace rnwebos
