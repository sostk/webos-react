// SPDX-License-Identifier: MIT
//
// ASS and SSA subtitles, drawn by libass as their author meant them. A thread draws; what it drew
// becomes PNG files for JS to show. Any thread.
#pragma once
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "Media.h"
#include "Png.h"

extern "C" {
#include <ass/ass.h>
#include <libavcodec/avcodec.h>
}

namespace direct {

class Styled {
 public:
  ~Styled();
  static bool knows(AVCodecID id) { return id == AV_CODEC_ID_ASS || id == AV_CODEC_ID_SSA; }
  bool open(int stream, const AVCodecParameters*);
  void addFont(const std::string& name, const AVCodecParameters*); // one that comes with the video
  void setVideo(int width, int height);
  bool has(int stream) const;
  void add(const AVPacket*, int64_t time, int64_t duration);
  void select(int stream);
  // What is drawn for now; the next call is taken to be `kAhead` later.
  Screen at(int64_t now);

 private:
  static constexpr int64_t kAhead = 100000;
  struct Box {
    int x0, y0, x1, y1;
  };
  struct Drawn {
    uint64_t key;
    Screen::Picture picture;
  };
  bool library(); // (locked)
  bool renderer(); // (locked)
  void thread();
  void draw(const ASS_Image*);
  mutable std::mutex mutex_; // libass's things
  ASS_Library* library_ = nullptr;
  ASS_Renderer* renderer_ = nullptr;
  std::map<int, ASS_Track*> tracks_;
  int width_ = 0, height_ = 0, canvasWidth_ = 1920, canvasHeight_ = 1080;
  size_t fontBytes_ = 0;

  std::mutex wantedMutex_;
  std::condition_variable wanted_;
  int selected_ = -1;
  int64_t time_ = kNone, last_ = kNone; // wanted; the position asked for last
  bool dirty_ = false, quit_ = false;
  Screen screen_;
  std::vector<Drawn> drawn_;
  std::deque<std::string> old_; // files not shown any more
  std::thread thread_;
};

} // namespace direct
