// Image loading for <Image>: http(s) through the HTTP client, file:// and paths relative to the
// app directory. Fetch + decode (stb_image) run on worker threads; GL upload happens on the UI
// thread in uploadReady(). Textures are premultiplied RGBA.
#pragma once
#include <GLES2/gl2.h>
#include <atomic>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace rnwebos {

struct ImageTexture {
  enum class State { Loading, Ready, Failed } state = State::Loading;
  GLuint texture = 0;
  int width = 0, height = 0;
  std::string error;
};

class ImageCache {
 public:
  void setAppDir(const std::string& dir) { appDir_ = dir; }
  // UI thread. Starts a load on first use.
  const ImageTexture& get(const std::string& uri);
  // UI thread: uploads decoded images; returns true if any became ready/failed (repaint).
  bool uploadReady();
  // UI thread: drop textures not used for a while when over budget.
  void trim(size_t budgetBytes);
  size_t bytes() const { return bytes_; }       // texture bytes held
  size_t count() const { return entries_.size(); }
  size_t loading() const { size_t n = 0; for (auto& [u, e] : entries_) n += e.state == ImageTexture::State::Loading; return n; }

 private:
  struct Decoded {
    std::string uri;
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    std::string error;
  };
  void startLoad(const std::string& uri);
  static void decode(std::shared_ptr<std::mutex> m, std::shared_ptr<std::vector<Decoded>> out,
                     std::string uri, std::string bytes);

  std::string appDir_;
  std::unordered_map<std::string, ImageTexture> entries_;
  std::list<std::string> lru_; // most recent at front
  std::unordered_map<std::string, std::list<std::string>::iterator> lruPos_;
  size_t bytes_ = 0;
  std::shared_ptr<std::mutex> readyMutex_ = std::make_shared<std::mutex>();
  std::shared_ptr<std::vector<Decoded>> ready_ = std::make_shared<std::vector<Decoded>>();
};

} // namespace rnwebos
