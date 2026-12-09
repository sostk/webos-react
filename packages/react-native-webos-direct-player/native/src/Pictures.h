// SPDX-License-Identifier: MIT
//
// Subtitles that are pictures (Blu-ray's PGS, DVD's, DVB's). The packets read lately are kept, and
// only the chosen track's are decoded. The pictures become PNG files for JS to show. Any thread.
#pragma once
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "Media.h"
#include "Png.h"

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace direct {

class Pictures {
 public:
  ~Pictures();
  static bool knows(AVCodecID);
  bool open(int stream, const AVCodecParameters*, AVRational timeBase); // false: not decoded
  bool has(int stream) const;
  void add(const AVPacket*, int64_t time); // time: the media's
  void flush();                            // the next packets are from somewhere else
  void select(int stream);                 // -1: none
  Screen at(int64_t now);

 private:
  struct Source {
    AVCodecParameters* parameters;
    AVRational timeBase;
    std::deque<std::pair<int64_t, AVPacket*>> packets; // media time
    size_t bytes = 0;
    int64_t last = kNone;
  };
  struct Picture {
    int x, y, width, height;
    std::vector<uint8_t> png;
    std::string uri; // once it is a file
  };
  struct Cue {
    int64_t from, to;
    int width, height;
    std::vector<Picture> pictures;
  };
  void decode(Source&, const AVPacket*, int64_t time); // (locked)
  void close();
  void drop(Cue&);
  mutable std::mutex mutex_;
  std::map<int, Source> sources_;
  AVCodecContext* decoder_ = nullptr;
  int selected_ = -1;
  std::deque<Cue> cues_; // of the chosen track, in the order they were read
  size_t bytes_ = 0;
};

} // namespace direct
