// SPDX-License-Identifier: MIT
#include "Pictures.h"

#include <algorithm>
#include <cstring>

namespace direct {
namespace {

constexpr int64_t kOpen = INT64_MAX;        // until the next one
constexpr int64_t kLongest = 10 * 1000000;  // an open one the next of which was never read
constexpr size_t kPackets = 3 << 20;        // kept of a track
constexpr int64_t kPacketsTime = 60 * 1000000;
constexpr size_t kPictures = 12 << 20;      // kept, as PNG

} // namespace

Pictures::~Pictures() {
  close();
  for (auto& [stream, s] : sources_) {
    for (auto& [time, p] : s.packets) av_packet_free(&p);
    avcodec_parameters_free(&s.parameters);
  }
}

void Pictures::drop(Cue& c) {
  for (Picture& p : c.pictures) {
    bytes_ -= p.png.size();
    removePicture(p.uri);
  }
}

void Pictures::close() {
  for (Cue& c : cues_) drop(c);
  cues_.clear();
  avcodec_free_context(&decoder_);
  selected_ = -1;
}

bool Pictures::knows(AVCodecID id) { return id == AV_CODEC_ID_HDMV_PGS_SUBTITLE || id == AV_CODEC_ID_DVD_SUBTITLE || id == AV_CODEC_ID_DVB_SUBTITLE; }

bool Pictures::open(int stream, const AVCodecParameters* p, AVRational timeBase) {
  if (!knows(p->codec_id) || !avcodec_find_decoder(p->codec_id)) return false;
  Source s{avcodec_parameters_alloc(), timeBase, {}, 0, kNone};
  avcodec_parameters_copy(s.parameters, p);
  std::lock_guard lock(mutex_);
  sources_[stream] = std::move(s);
  return true;
}

bool Pictures::has(int stream) const {
  std::lock_guard lock(mutex_);
  return sources_.count(stream);
}

void Pictures::add(const AVPacket* p, int64_t time) {
  if (time == kNone) return;
  std::lock_guard lock(mutex_);
  auto it = sources_.find(p->stream_index);
  if (it == sources_.end()) return;
  Source& s = it->second;
  s.packets.emplace_back(time, av_packet_clone(p));
  s.bytes += size_t(p->size);
  s.last = time;
  while (s.bytes > kPackets || s.packets.front().first < time - kPacketsTime) {
    s.bytes -= size_t(s.packets.front().second->size);
    av_packet_free(&s.packets.front().second);
    s.packets.pop_front();
    if (s.packets.empty()) break;
  }
  if (it->first == selected_) decode(s, p, time);
}

void Pictures::flush() {
  std::lock_guard lock(mutex_);
  for (auto& [stream, s] : sources_) { // what is kept is of one stretch
    for (auto& [time, p] : s.packets) av_packet_free(&p);
    s.packets.clear();
    s.bytes = 0;
  }
  for (Cue& c : cues_)
    if (c.to == kOpen) c.to = c.from + kLongest;
  if (decoder_) avcodec_flush_buffers(decoder_);
}

void Pictures::select(int stream) {
  std::lock_guard lock(mutex_);
  if (stream == selected_) return;
  close();
  auto it = sources_.find(stream);
  if (it == sources_.end()) return;
  Source& s = it->second;
  const AVCodec* codec = avcodec_find_decoder(s.parameters->codec_id);
  decoder_ = avcodec_alloc_context3(codec);
  avcodec_parameters_to_context(decoder_, s.parameters);
  decoder_->pkt_timebase = s.timeBase;
  if (avcodec_open2(decoder_, codec, nullptr) < 0) {
    avcodec_free_context(&decoder_);
    return;
  }
  selected_ = stream;
  for (auto& [time, p] : s.packets) decode(s, p, time);
}

void Pictures::decode(Source& s, const AVPacket* p, int64_t time) {
  AVSubtitle subtitle{};
  int got = 0;
  if (avcodec_decode_subtitle2(decoder_, &subtitle, &got, p) < 0 || !got) return;
  Cue c{time + int64_t(subtitle.start_display_time) * 1000, kOpen, decoder_->width, decoder_->height, {}};
  // PGS says nothing of the end: the next one, or an empty one, is
  if (subtitle.end_display_time != UINT32_MAX && subtitle.end_display_time > subtitle.start_display_time) c.to = time + int64_t(subtitle.end_display_time) * 1000;
  else if (s.parameters->codec_id != AV_CODEC_ID_HDMV_PGS_SUBTITLE && p->duration > 0) c.to = c.from + av_rescale_q(p->duration, s.timeBase, AVRational{1, 1000000});
  for (unsigned i = 0; i < subtitle.num_rects; ++i) {
    const AVSubtitleRect& r = *subtitle.rects[i];
    if (r.type != SUBTITLE_BITMAP || r.w <= 0 || r.h <= 0 || r.w > 4096 || r.h > 4096 || !r.data[0] || !r.data[1]) continue;
    uint32_t palette[256] = {};
    std::memcpy(palette, r.data[1], size_t(std::clamp(r.nb_colors, 0, 256)) * 4);
    c.pictures.push_back({r.x, r.y, r.w, r.h, png(r.data[0], r.linesize[0], r.w, r.h, palette), {}});
    c.width = std::max(c.width, r.x + r.w);
    c.height = std::max(c.height, r.y + r.h);
  }
  avsubtitle_free(&subtitle);
  // read again after a seek back
  cues_.erase(std::remove_if(cues_.begin(), cues_.end(), [&](Cue& o) { return o.from == c.from && (drop(o), true); }), cues_.end());
  for (Cue& o : cues_)
    if (o.from < c.from && o.to > c.from) o.to = c.from;
  for (const Cue& o : cues_) // (it is before ones known already)
    if (o.from > c.from) c.to = std::min(c.to, o.from);
  if (c.pictures.empty()) return;
  for (const Picture& x : c.pictures) bytes_ += x.png.size();
  cues_.push_back(std::move(c));
  while (bytes_ > kPictures && cues_.size() > 1) {
    drop(cues_.front());
    cues_.pop_front();
  }
}

Screen Pictures::at(int64_t now) {
  std::lock_guard lock(mutex_);
  Screen out;
  for (Cue& c : cues_) {
    const bool shown = c.from <= now && now < c.to;
    for (Picture& p : c.pictures) {
      if (shown && p.uri.empty()) p.uri = writePicture(p.png);
      if (!shown && !p.uri.empty() && (now > c.to + 2000000 || now < c.from - 2000000)) {
        removePicture(p.uri);
        p.uri.clear();
      }
      if (!shown || p.uri.empty()) continue;
      out.width = c.width;
      out.height = c.height;
      out.pictures.push_back({p.uri, p.x, p.y, p.width, p.height});
    }
  }
  return out;
}

} // namespace direct
