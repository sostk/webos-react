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
  int width = 0, height = 0;             // the texture (decoded at the size it is drawn)
  int sourceWidth = 0, sourceHeight = 0; // the image file
  std::string error;
  // the box the current/last load was decoded for (0x0 = full size); a load in flight, its id
  int boxW = 0, boxH = 0;
  bool reloading = false;
  uint64_t loadId = 0;
  uint64_t version = 0; // new for every texture upload (GL may hand out a deleted texture's id again)
  uint64_t usedPass = 0; // the last paint pass that drew it (on screen then: never trimmed)
};

class ImageCache {
 public:
  void setAppDir(const std::string& dir) { appDir_ = dir; }
  // UI thread. Starts a load on first use. boxW x boxH: the pixels it is drawn in (0x0: full
  // size); the image is decoded no larger than needed to cover it, and loaded again, bigger, when a
  // larger box is asked for later (the smaller texture is drawn meanwhile).
  // shown: drawn in this pass (false: loaded ahead, just off screen).
  const ImageTexture& get(const std::string& uri, int boxW = 0, int boxH = 0, bool shown = true);
  // UI thread: a paint pass starts (every image it draws is kept by trim until the next one).
  void beginPass() { ++pass_; }
  // UI thread: uploads decoded images; returns true if any became ready/failed (repaint).
  bool uploadReady();
  // UI thread: when over budget, drop the least recently used textures not on screen.
  void trim(size_t budgetBytes);
  size_t bytes() const { return bytes_; }       // texture bytes held
  size_t count() const { return entries_.size(); }
  size_t loading() const { size_t n = 0; for (auto& [u, e] : entries_) n += e.state == ImageTexture::State::Loading; return n; }

 private:
  struct Decoded {
    std::string uri;
    uint64_t loadId = 0;
    int width = 0, height = 0, sourceWidth = 0, sourceHeight = 0;
    std::vector<uint8_t> rgba;
    std::string error;
  };
  void startLoad(const std::string& uri, ImageTexture& e);
  static void decode(std::shared_ptr<std::mutex> m, std::shared_ptr<std::vector<Decoded>> out,
                     std::string uri, uint64_t loadId, int boxW, int boxH, std::string bytes);
  uint64_t nextLoadId_ = 0;
  uint64_t pass_ = 0;
  bool overLogged_ = false;

  std::string appDir_;
  std::unordered_map<std::string, ImageTexture> entries_;
  std::list<std::string> lru_; // most recent at front
  std::unordered_map<std::string, std::list<std::string>::iterator> lruPos_;
  size_t bytes_ = 0;
  std::shared_ptr<std::mutex> readyMutex_ = std::make_shared<std::mutex>();
  std::shared_ptr<std::vector<Decoded>> ready_ = std::make_shared<std::vector<Decoded>>();
};

} // namespace rnwebos
