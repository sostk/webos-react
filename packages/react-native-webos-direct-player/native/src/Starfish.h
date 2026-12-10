// SPDX-License-Identifier: MIT
//
// The TV's hardware decoders through LG's StarfishMediaAPIs (libplayerAPIs.so.1), which every webOS
// from 1 to 26 has in one of these forms:
//   webOS 1        constructor without arguments, Load without a context, old std::string
//   webOS 2        constructor (const char*), Load without a context, old std::string
//   webOS 3 - 3.5  Load with a context, old std::string
//   webOS 4 - 4.5  new std::string
//   webOS 5 +      the picture goes to a video window (option.windowId)
// Before webOS 5 the picture is placed with LG's ACB library (webOS 2 - 4.5) or, on webOS 1, by the
// pipeline itself. One thread at a time may call a Decoder, except position() and setArea().
#pragma once
#include <atomic>
#include <string>

#include "Media.h"

namespace direct {

class Decoder {
 public:
  enum class Fed { Yes, Full, Failed };
  explicit Decoder(std::string windowId, TvInfo tv) : windowId_(std::move(windowId)), tv_(tv) {}
  ~Decoder() { unload(); }

  static std::string unavailable(); // why this TV can't, or ""
  static bool needsWindow();        // webOS 5+
  static bool dolbyVision();        // webOS 4+, if the TV has it
  static bool decodes(const char* codec); // LG's name
  // the largest picture and frame rate the TV decodes in that codec (rate 0: not said)
  static void largest(const char* codec, int& width, int& height, int& rate);

  bool load(const Format&, std::string& error);
  void unload();
  void setSpeed(double s) { speed_ = s; }          // before load(); the packets' times stay the media's
  void setAudioDelay(int64_t t) { audioDelay_ = t; } // kNone: what this TV's PCM needs
  Fed feed(const Packet&);
  void poll(); // often: starts playing once the TV has loaded
  bool canSeek() const; // in what is loaded
  bool seek(int64_t pts);   // false: load again instead
  bool pause(bool paused);
  void finish();            // no more packets
  bool ended() const;
  std::string error() const;
  int64_t position() const; // the picture on screen, or kNone
  void setArea(int x, int y, int w, int h);

  struct Session;

 private:
  void start();
  std::string windowId_;
  TvInfo tv_;
  Session* session_ = nullptr;
  std::atomic<int64_t> origin_{kNone}; // media time at the decoder's zero
  bool fed_ = false, started_ = false, paused_ = false, refused_ = false; // refused: Seek failed
  std::atomic<double> speed_{1};
  int64_t audioDelay_ = kNone, delay_ = 0;
  int refusals_ = 0;
  std::atomic<int> x_{0}, y_{0}, w_{1920}, h_{1080};
};

} // namespace direct
