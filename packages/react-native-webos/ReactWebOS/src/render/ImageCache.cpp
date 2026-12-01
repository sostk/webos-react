#include "ImageCache.h"
#include <react/http/IHttpClient.h>
#include <folly/io/IOBuf.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#include <stb_image.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <thread>

namespace rnwebos {

static constexpr int kMaxTextureSide = 2048; // UI is 1080p; bigger images are downsampled

const ImageTexture& ImageCache::get(const std::string& uri) {
  auto it = entries_.find(uri);
  if (it == entries_.end()) {
    it = entries_.emplace(uri, ImageTexture{}).first;
    startLoad(uri);
  }
  if (auto p = lruPos_.find(uri); p != lruPos_.end()) lru_.erase(p->second);
  lru_.push_front(uri);
  lruPos_[uri] = lru_.begin();
  return it->second;
}

void ImageCache::decode(std::shared_ptr<std::mutex> m, std::shared_ptr<std::vector<Decoded>> out,
                        std::string uri, std::string bytes) {
  Decoded d;
  d.uri = std::move(uri);
  int w = 0, h = 0, n = 0;
  stbi_uc* px = bytes.empty() ? nullptr
      : stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(bytes.data()), int(bytes.size()), &w, &h, &n, 4);
  if (!px) {
    d.error = bytes.empty() ? "empty response" : stbi_failure_reason();
  } else {
    // integer box downsample until it fits
    int step = 1;
    while (w / step > kMaxTextureSide || h / step > kMaxTextureSide) step *= 2;
    d.width = w / step;
    d.height = h / step;
    d.rgba.resize(size_t(d.width) * d.height * 4);
    for (int y = 0; y < d.height; ++y)
      for (int x = 0; x < d.width; ++x) {
        unsigned acc[4] = {0, 0, 0, 0};
        for (int sy = 0; sy < step; ++sy)
          for (int sx = 0; sx < step; ++sx) {
            const stbi_uc* s = px + (size_t(y * step + sy) * w + (x * step + sx)) * 4;
            for (int c = 0; c < 4; ++c) acc[c] += s[c];
          }
        uint8_t* o = &d.rgba[(size_t(y) * d.width + x) * 4];
        unsigned a = acc[3] / (step * step);
        for (int c = 0; c < 3; ++c) o[c] = uint8_t((acc[c] / (step * step)) * a / 255); // premultiply
        o[3] = uint8_t(a);
      }
    stbi_image_free(px);
  }
  std::lock_guard lock(*m);
  out->push_back(std::move(d));
}

void ImageCache::startLoad(const std::string& uri) {
  auto m = readyMutex_;
  auto out = ready_;
  if (uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0) {
    static auto client = facebook::react::getHttpClientFactory()();
    auto body = std::make_shared<std::string>();
    auto status = std::make_shared<uint16_t>(0);
    facebook::react::http::NetworkCallbacks cb;
    cb.onResponse = [status](uint16_t code, facebook::react::http::Headers) { *status = code; };
    cb.onBody = [body](std::unique_ptr<folly::IOBuf> buf) {
      for (auto& r : *buf) body->append(reinterpret_cast<const char*>(r.data()), r.size());
    };
    cb.onResponseComplete = [m, out, uri, body, status](std::string error, bool) {
      if (!error.empty() || *status >= 400) {
        std::lock_guard lock(*m);
        out->push_back({uri, 0, 0, {}, error.empty() ? "HTTP " + std::to_string(*status) : error});
        return;
      }
      decode(m, out, uri, std::move(*body));
    };
    client->sendRequest(std::move(cb), "GET", uri, {}, {}, 30000, std::nullopt).release(); // token not needed
    return;
  }
  std::string path = uri.rfind("file://", 0) == 0 ? uri.substr(7) : uri;
  if (!path.empty() && path[0] != '/') path = appDir_ + "/" + path;
  std::thread([m, out, uri, path] {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    decode(m, out, uri, ss.str());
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
    if (it == entries_.end()) continue;
    auto& e = it->second;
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
    e.state = ImageTexture::State::Ready;
    bytes_ += size_t(d.width) * d.height * 4;
  }
  return !batch.empty();
}

void ImageCache::trim(size_t budget) {
  while (bytes_ > budget && lru_.size() > 1) {
    const std::string uri = lru_.back();
    auto it = entries_.find(uri);
    if (it != entries_.end() && it->second.state == ImageTexture::State::Loading) break; // keep in-flight
    if (it != entries_.end()) {
      if (it->second.texture) {
        glDeleteTextures(1, &it->second.texture);
        bytes_ -= size_t(it->second.width) * it->second.height * 4;
      }
      entries_.erase(it);
    }
    lruPos_.erase(uri);
    lru_.pop_back();
  }
}

} // namespace rnwebos
