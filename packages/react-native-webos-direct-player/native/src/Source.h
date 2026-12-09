// SPDX-License-Identifier: MIT
//
// What is played: a file (FileSource) or an HLS or DASH stream (StreamSource). One thread, except
// cancel(), textAt(), picturesAt() and setText().
#pragma once
#include <atomic>
#include <memory>

#include "Converter.h"
#include "Http.h"
#include "Pictures.h"
#include "Styled.h"

namespace direct {

class Source {
 public:
  struct Limits { // streams: the largest picture and bits a second to play (0: any)
    int height = 0;
    int64_t bitrate = 0;
  };
  static std::unique_ptr<Source> make(const std::string& uri, const Limits&);
  virtual ~Source() = default;
  virtual bool open(const std::string& uri, const Headers&, const TvInfo&, std::string& error) = 0;
  virtual bool select(int audio, Format&, std::string& error) = 0; // audio: a track, -1 for the default
  virtual bool seek(int64_t to) = 0;
  enum class Read { Packets, Nothing, End, Failed };
  virtual Read read(std::deque<Packet>& out) = 0;
  virtual void cancel() = 0;
  virtual std::string error() const = 0;
  virtual void setText(int track) {
    pictures_.select(track);
    styled_.select(styled_.has(track) ? track : -1);
  }
  void setSpeed(double s) { converter_.setSpeed(s); }     // both: before select()
  void setLossless(bool on) { converter_.setLossless(on); }
  virtual int64_t start() const { return 0; } // where playing begins (a live stream: near its end)

  const std::vector<Track>& tracks() const { return tracks_; }
  int64_t duration() const { return duration_; }
  int audio() const { return audio_; }
  std::string textAt(int stream, int64_t time) const { return cues_.at(stream, time); }
  Screen picturesAt(int64_t time) {
    Screen s = styled_.at(time);
    return s.pictures.empty() ? pictures_.at(time) : s;
  }

 protected:
  std::vector<Track> tracks_;
  int64_t duration_ = kNone;
  int audio_ = -1;
  Converter converter_;
  Cues cues_;
  Pictures pictures_;
  Styled styled_;
};

class FileSource final : public Source {
 public:
  ~FileSource() override;
  bool open(const std::string& uri, const Headers&, const TvInfo&, std::string& error) override;
  bool select(int audio, Format&, std::string& error) override;
  bool seek(int64_t to) override;
  Read read(std::deque<Packet>& out) override;
  void cancel() override;
  std::string error() const override { return http_ ? http_->error() : std::string(); }

 private:
  int64_t time(int64_t t, const AVStream*) const;
  void readText(const AVPacket*, const AVStream*);
  TvInfo tv_;
  std::unique_ptr<HttpFile> http_;
  std::atomic<bool> cancelled_{false};
  AVIOContext* io_ = nullptr;
  AVFormatContext* file_ = nullptr;
  AVPacket* packet_ = nullptr;
  int64_t start_ = 0;
  int video_ = -1;
  std::map<int, AVCodecContext*> texts_;
};

} // namespace direct
