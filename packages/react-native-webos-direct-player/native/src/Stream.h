// SPDX-License-Identifier: MIT
//
// An HLS or DASH stream. Segments are downloaded whole, one at a time, whichever of picture and sound
// is behind; the size of the picture follows how fast they come.
#pragma once
#include <chrono>

#include "Manifest.h"
#include "Source.h"

namespace direct {

class StreamSource final : public Source {
 public:
  explicit StreamSource(Limits limits) : limits_(limits) {}
  bool open(const std::string& uri, const Headers&, const TvInfo&, std::string& error) override;
  bool select(int audio, Format&, std::string& error) override;
  bool seek(int64_t to) override;
  Read read(std::deque<Packet>& out) override;
  void cancel() override { fetcher_->cancel(); }
  std::string error() const override { return error_; }
  void setText(int track) override { textWanted_ = track; }
  int64_t start() const override { return begin_; }

 private:
  struct Lane {
    std::vector<Rendition>* from = nullptr;
    size_t current = 0;
    int64_t next = 0;    // the time wanted
    bool jumped = true;  // it is from a seek, not from going on
    bool end = false;
  };
  enum class Loaded { Yes, Later, End, Failed };
  Loaded load(Lane&, Kind, std::deque<Packet>& out);
  Loaded loadText();
  Loaded find(Lane&, Segment&);       // the next segment
  bool ready(Rendition&);             // its segments are known
  bool refresh(Lane&);                // live: look for more
  bool get(const Part&, std::vector<uint8_t>& out);
  bool segment(const Segment&, std::vector<uint8_t>& out);
  bool demux(const std::vector<uint8_t>& bytes, Kind, const Segment&, const Rendition&, std::deque<Packet>& out);
  void chooseVideo();
  void pickLanes(int audio);

  Limits limits_;
  TvInfo tv_;
  std::string uri_, error_;
  std::unique_ptr<Fetcher> fetcher_ = std::make_unique<Fetcher>();
  Manifest manifest_;
  Lane video_, sound_, text_;
  std::atomic<int> textWanted_{-1};
  int textNow_ = -1;
  std::vector<int> audioTracks_, textTracks_; // track -> group
  double speed_ = 0; // bits a second
  int64_t base_ = 0, begin_ = 0, at_ = 0;
  std::chrono::steady_clock::time_point refreshed_{};
  std::map<int, int64_t> offsets_; // per stretch (HLS)
  std::map<std::string, std::vector<uint8_t>> inits_, keys_;
  Part cachedPart_[2];             // the last segment of each kind
  std::vector<uint8_t> cached_[2];
  VideoFormat videoFormat_;
  std::optional<AudioFormat> audioFormat_;
  bool audioKnown_ = false;
};

} // namespace direct
