// SPDX-License-Identifier: MIT
//
// FFmpeg's packets made into what the decoder takes; and the subtitles read so far.
#pragma once
#include <deque>
#include <map>
#include <mutex>

#include "Media.h"
#include "Nal.h"
#include "Stretch.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libswresample/swresample.h>
}

namespace direct {

std::string problem(int code);
const char* videoCodec(AVCodecID); // LG's name, or null
bool isText(AVCodecID);
std::string words(const char* ass); // an ASS event's, without its styling

class Converter {
 public:
  ~Converter() { closeAudio(); }
  bool video(const AVCodecParameters*, AVRational rate, const TvInfo&, VideoFormat&, std::string& error);
  bool audio(const AVCodecParameters*, AudioFormat&, std::string& error);
  void noAudio() { closeAudio(); }
  void setSpeed(double s) { speed_ = s; }     // both: before audio()
  void setLossless(bool on) { lossless_ = on; } // stereo that has to be decoded stays PCM
  void flush(); // the next packets are from somewhere else
  bool videoPacket(const AVPacket*, const AVCodecParameters*, int64_t pts, std::deque<Packet>& out);
  // offset: media time less the packet's own (both microseconds)
  void audioPacket(const AVPacket*, const AVCodecParameters*, AVRational timeBase, int64_t offset, std::deque<Packet>& out);
  bool started() const { return !needKey_; } // a key picture has been passed on

 private:
  void makePackets(std::deque<Packet>& out);
  bool openEncoder(const AVCodecParameters*, AudioFormat&, std::string& error);
  void closeAudio();
  void convertAudio(const AVPacket*, AVRational timeBase, int64_t offset, std::deque<Packet>& out);
  NalStream nal_;
  bool needKey_ = true;
  // sound the decoder doesn't take: decoded, and made into AC-3 or left PCM (no encoder_)
  AVCodecContext *decoder_ = nullptr, *encoder_ = nullptr;
  SwrContext* resampler_ = nullptr;
  AVAudioFifo* fifo_ = nullptr;
  AVFrame *decoded_ = nullptr, *block_ = nullptr;
  Stretch stretch_;
  double speed_ = 1;
  bool lossless_ = false;
  int channels_ = 0, rate_ = 0, frame_ = 0; // made
  int64_t anchor_ = kNone;                  // the media time of the first sample
  int64_t samplesIn_ = 0, samplesOut_ = 0;  // since; before and after the change of speed
};

// Any thread
class Cues {
 public:
  void add(int stream, int64_t from, int64_t to, std::string text);
  std::string at(int stream, int64_t now) const;

 private:
  struct Cue {
    int64_t from, to;
    std::string text;
  };
  mutable std::mutex mutex_;
  std::map<int, std::vector<Cue>> cues_;
};

} // namespace direct
