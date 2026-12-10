// SPDX-License-Identifier: MIT
//
// A web page's MediaSource (MediaSourcePlayer.cpp): its SourceBuffers' segments, appended by the page
// (a WebView's engine splits what it appends into whole segments), played in time order. A segment the
// player needs that is not there yet is waited for: the page appends it, as it does after a seek.
#pragma once
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>

#include "Source.h"

namespace direct {

class MseSource final : public Source {
 public:
  // From the page, any thread. A buffer's kind comes from its type ("video/mp4; codecs=...").
  int addBuffer(const std::string& mime);
  void append(int buffer, bool init, double start, double end, std::vector<uint8_t> bytes);
  void remove(int buffer, double start, double end); // its media segments within [start, end)
  void setDuration(double seconds);
  void setEnded(bool ended); // endOfStream(): nothing more comes (until the next append)
  void picture(int& width, int& height) const;

  bool open(const std::string&, const Headers&, const TvInfo& tv, std::string&) override;
  bool select(int audio, Format&, std::string& error) override;
  bool seek(int64_t to) override;
  Read read(std::deque<Packet>& out) override;
  void cancel() override;
  std::string error() const override;
  int64_t start() const override;

 private:
  using Bytes = std::shared_ptr<const std::vector<uint8_t>>;
  struct Segment {
    double start = 0, end = 0;
    size_t init = 0; // the init segment before it (index into Buffer::inits)
    Bytes bytes;
  };
  struct Buffer {
    bool video = false;
    std::vector<Bytes> inits;
    std::map<double, Segment> segments; // by start
    double next = 0;                    // the time wanted next
    bool done = false;                  // read to the end
  };
  enum class Got { Yes, Wait, End };
  Got take(Buffer&, Segment&, Bytes& init); // (locked)
  bool demux(const Segment&, const std::vector<uint8_t>& init, bool video, bool withAudio, std::deque<Packet>& out);

  mutable std::mutex mutex_;
  std::condition_variable changed_;
  std::vector<Buffer> buffers_;
  int video_ = -1, sound_ = -1; // buffers
  bool ended_ = false, cancelled_ = false;
  double duration_s_ = -1;
  TvInfo tv_;
  std::string error_;
  VideoFormat videoFormat_;
  std::optional<AudioFormat> audioFormat_;
  bool audioKnown_ = false;
};

} // namespace direct
