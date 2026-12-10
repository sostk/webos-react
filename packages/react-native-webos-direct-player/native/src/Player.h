// SPDX-License-Identifier: MIT
//
// One playback: a thread reads the source, another feeds the decoder and does what the app asks.
#pragma once
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "Source.h"
#include "Starfish.h"

namespace direct {

enum class State { Opening, Ready, Playing, Paused, Seeking, Ended, Error };
const char* stateName(State);

class Player {
 public:
  struct Options {
    std::string uri, windowId;
    Headers headers;
    TvInfo tv;
    Source::Limits limits;
    bool lossless = false;       // decoded stereo stays PCM
    int64_t audioDelay = kNone;  // kNone: the TV's own
    std::unique_ptr<Source> source; // instead of one for uri (a page's MediaSource)
  };
  explicit Player(Options);
  ~Player(); // waits for the decoder

  void play();
  void pause();
  void release(); // pause, and give the decoder back (the app is in the background)
  void seek(int64_t to);
  void setAudio(int stream);
  void setText(int stream);
  void setSpeed(double);
  void setTextDelay(int64_t t); // subtitles shown this much later (earlier if negative)
  void setArea(int x, int y, int w, int h);

  struct Status {
    State state = State::Opening;
    bool buffering = false;
    int64_t position = 0, duration = kNone;
    int64_t loaded = 0; // read up to here (queued for the decoder)
    int audio = -1;
    int width = 0, height = 0; // the picture
    std::string error, text;
    Screen pictures; // subtitles
  };
  Status status() const;
  std::vector<Track> tracks() const;

 private:
  int64_t textDelay_ = 0;
  struct Wanted { // by the app
    bool playing = false, released = false;
    std::optional<int64_t> seek;
    std::optional<int> audio;
    double speed = 1;
    int area[4] = {0, 0, 1920, 1080};
  };
  struct Lane {
    std::deque<Packet> packets;
    size_t bytes = 0;
  };
  void feedThread();
  void readThread();
  void fail(const std::string&);
  void stopReading();
  void startReading();
  bool jump(int64_t to, bool reload);
  Lane& lane(Kind k) { return lanes_[k == Kind::Audio]; }
  bool full() const;
  int64_t ahead() const; // media queued past the position

  Options options_;
  std::unique_ptr<Source> source_;
  std::unique_ptr<Decoder> decoder_;
  Format format_;

  mutable std::mutex mutex_;
  std::condition_variable changed_;
  Wanted wanted_;
  Status status_;
  std::vector<Track> tracks_;
  int text_ = -1;
  Lane lanes_[2];
  bool quit_ = false, readStop_ = false, readEnd_ = false;
  std::string readError_;
  int64_t skipTo_ = kNone;  // once a fresh load plays (it starts from a key picture before)
  int64_t lastFed_ = kNone; // the latest picture given to the decoder

  std::thread reader_, feeder_;
};

} // namespace direct
