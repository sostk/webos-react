// SPDX-License-Identifier: MIT
#include "Mse.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

extern "C" {
#include <libavutil/mem.h>
}

namespace direct {
namespace {

constexpr double kGap = 0.35;          // seconds between segments still taken as going on
constexpr double kEdge = 0.001;
constexpr int64_t kSecond = 1000000;

struct Memory {
  const std::vector<uint8_t>& init;
  const std::vector<uint8_t>& media;
  size_t at = 0;
  size_t size() const { return init.size() + media.size(); }
};

} // namespace

int MseSource::addBuffer(const std::string& mime) {
  std::lock_guard lock(mutex_);
  Buffer b;
  b.video = mime.rfind("video/", 0) == 0;
  buffers_.push_back(std::move(b));
  const int index = int(buffers_.size()) - 1;
  if (buffers_.back().video && video_ < 0) video_ = index;
  else if (!buffers_.back().video && sound_ < 0) sound_ = index;
  std::printf("[direct] MediaSource buffer %d: %s\n", index, mime.c_str());
  changed_.notify_all();
  return index;
}

void MseSource::append(int buffer, bool init, double start, double end, std::vector<uint8_t> bytes) {
  auto shared = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
  std::lock_guard lock(mutex_);
  if (buffer < 0 || buffer >= int(buffers_.size())) return;
  Buffer& b = buffers_[size_t(buffer)];
  ended_ = false; // an append reopens it
  if (init) {
    b.inits.push_back(std::move(shared));
  } else if (!b.inits.empty() && end > start) {
    // a segment over others replaces them (a page appends a better quality over what it had)
    for (auto it = b.segments.lower_bound(start - 60); it != b.segments.end() && it->first < end;) {
      if (it->second.end > start + kEdge && it->first < end - kEdge) it = b.segments.erase(it);
      else ++it;
    }
    b.segments[start] = {start, end, b.inits.size() - 1, std::move(shared)};
  }
  changed_.notify_all();
}

void MseSource::remove(int buffer, double start, double end) {
  std::lock_guard lock(mutex_);
  if (buffer < 0 || buffer >= int(buffers_.size())) return;
  auto& segments = buffers_[size_t(buffer)].segments;
  for (auto it = segments.begin(); it != segments.end();) {
    if (it->first >= start - kEdge && it->second.end <= end + kEdge) it = segments.erase(it);
    else ++it;
  }
}

void MseSource::setDuration(double seconds) {
  std::lock_guard lock(mutex_);
  duration_s_ = seconds;
  if (std::isfinite(seconds) && seconds > 0) duration_ = int64_t(seconds * kSecond);
}

void MseSource::setEnded(bool ended) {
  std::lock_guard lock(mutex_);
  ended_ = ended;
  changed_.notify_all();
}

void MseSource::picture(int& width, int& height) const {
  std::lock_guard lock(mutex_);
  width = videoFormat_.width;
  height = videoFormat_.height;
}

bool MseSource::open(const std::string&, const Headers&, const TvInfo& tv, std::string&) {
  tv_ = tv;
  return true;
}

void MseSource::cancel() {
  std::lock_guard lock(mutex_);
  cancelled_ = true;
  changed_.notify_all();
}

std::string MseSource::error() const {
  std::lock_guard lock(mutex_);
  return error_;
}

int64_t MseSource::start() const {
  std::lock_guard lock(mutex_);
  if (video_ < 0 || buffers_[size_t(video_)].segments.empty()) return 0;
  return int64_t(buffers_[size_t(video_)].segments.begin()->first * kSecond);
}

// The segment at the buffer's next time: the one holding it, or one starting just after it
MseSource::Got MseSource::take(Buffer& b, Segment& s, Bytes& init) {
  auto it = b.segments.upper_bound(b.next + kEdge);
  if (it != b.segments.begin()) {
    auto before = std::prev(it);
    if (before->second.end > b.next + kEdge) it = before;
  }
  if (it == b.segments.end() || it->first > b.next + kGap) {
    const bool more = it != b.segments.end();
    return ended_ && !more ? Got::End : Got::Wait;
  }
  s = it->second;
  init = b.inits[s.init];
  b.next = s.end;
  return Got::Yes;
}

bool MseSource::select(int, Format& f, std::string& error) {
  // the first segment of each buffer, to see what they are
  Segment vs, as;
  Bytes vi, ai;
  {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [&] {
      if (cancelled_) return true;
      if (video_ < 0 || buffers_[size_t(video_)].segments.empty()) return false;
      return sound_ < 0 || !buffers_[size_t(sound_)].segments.empty();
    });
    if (cancelled_) {
      error = "closed";
      return false;
    }
    const auto& v = buffers_[size_t(video_)];
    vs = v.segments.begin()->second;
    vi = v.inits[vs.init];
    if (sound_ >= 0) {
      const auto& a = buffers_[size_t(sound_)];
      as = a.segments.begin()->second;
      ai = a.inits[as.init];
    }
  }
  audioKnown_ = false;
  audioFormat_.reset();
  converter_.noAudio();
  std::deque<Packet> seen;
  if (!demux(vs, *vi, true, sound_ < 0, seen) || (sound_ >= 0 && !demux(as, *ai, false, true, seen))) {
    error = error_;
    return false;
  }
  f = {};
  f.video = videoFormat_;
  f.audio = audioFormat_;
  tracks_.clear();
  Track v;
  v.stream = 0;
  v.type = "video";
  v.width = videoFormat_.width;
  v.height = videoFormat_.height;
  tracks_.push_back(v);
  if (audioFormat_) {
    Track a;
    a.stream = 1;
    a.type = "audio";
    a.channels = audioFormat_->channels;
    tracks_.push_back(a);
    audio_ = 1;
  }
  converter_.flush();
  return true;
}

bool MseSource::seek(int64_t to) {
  std::lock_guard lock(mutex_);
  for (Buffer& b : buffers_) {
    b.next = double(to) / kSecond;
    b.done = false;
  }
  converter_.flush();
  changed_.notify_all();
  return true;
}

Source::Read MseSource::read(std::deque<Packet>& out) {
  Segment s;
  Bytes init;
  bool video = false, withAudio = false;
  {
    std::unique_lock lock(mutex_);
    if (cancelled_) return Read::End;
    // the buffer furthest behind that has its next segment; the end once each is read to its end
    std::vector<int> order;
    for (int i : {video_, sound_})
      if (i >= 0 && !buffers_[size_t(i)].done) order.push_back(i);
    if (order.empty()) return Read::End;
    std::sort(order.begin(), order.end(), [&](int a, int b) { return buffers_[size_t(a)].next < buffers_[size_t(b)].next; });
    bool got = false;
    for (int i : order) {
      Buffer& b = buffers_[size_t(i)];
      const Got g = take(b, s, init);
      if (g == Got::End) b.done = true;
      if (g != Got::Yes) continue;
      got = true;
      video = i == video_;
      withAudio = video && sound_ < 0;
      break;
    }
    if (!got) {
      if (std::all_of(order.begin(), order.end(), [&](int i) { return buffers_[size_t(i)].done; })) return Read::End;
      changed_.wait_for(lock, std::chrono::milliseconds(100)); // for the page to append it
      return Read::Nothing;
    }
  }
  return demux(s, *init, video, withAudio, out) ? Read::Packets : Read::Failed;
}

// An init segment and a media segment after it, read as one file
bool MseSource::demux(const Segment& s, const std::vector<uint8_t>& init, bool video, bool withAudio, std::deque<Packet>& out) {
  Memory memory{init, *s.bytes};
  constexpr int kSize = 32 << 10;
  AVIOContext* io = avio_alloc_context(static_cast<uint8_t*>(av_malloc(kSize)), kSize, 0, &memory,
    [](void* p, uint8_t* to, int size) -> int {
      auto& m = *static_cast<Memory*>(p);
      size_t n = 0;
      while (n < size_t(size) && m.at < m.size()) {
        const bool first = m.at < m.init.size();
        const std::vector<uint8_t>& from = first ? m.init : m.media;
        const size_t at = first ? m.at : m.at - m.init.size();
        const size_t k = std::min(size_t(size) - n, from.size() - at);
        std::memcpy(to + n, from.data() + at, k);
        n += k;
        m.at += k;
      }
      return n == 0 ? AVERROR_EOF : int(n);
    }, nullptr,
    [](void* p, int64_t to, int whence) -> int64_t {
      auto& m = *static_cast<Memory*>(p);
      if (whence & AVSEEK_SIZE) return int64_t(m.size());
      if (to < 0 || to > int64_t(m.size())) return AVERROR(EINVAL);
      m.at = size_t(to);
      return to;
    });
  AVFormatContext* f = avformat_alloc_context();
  f->pb = io;
  f->probesize = 2 << 20;
  f->max_analyze_duration = 500000;
  int result = avformat_open_input(&f, "", nullptr, nullptr); // (frees f if it fails)
  if (result >= 0 && std::strstr(f->iformat->name, "matroska")) result = avformat_find_stream_info(f, nullptr);
  int v = -1, a = -1;
  bool ok = result >= 0;
  std::string why;
  if (!ok) {
    why = "a piece of the page's video could not be read: " + problem(result);
  } else if (video) {
    v = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (withAudio) a = av_find_best_stream(f, AVMEDIA_TYPE_AUDIO, -1, v, nullptr, 0);
    if (v < 0) {
      ok = false;
      why = "the page's video buffer has no video";
    }
  } else {
    a = av_find_best_stream(f, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
  }
  if (ok && v >= 0) {
    VideoFormat made;
    ok = converter_.video(f->streams[v]->codecpar, av_guess_frame_rate(f, f->streams[v], nullptr), tv_, made, why);
    if (ok) {
      std::lock_guard lock(mutex_);
      videoFormat_ = made;
    }
  }
  if (ok && a >= 0 && !audioKnown_) {
    AudioFormat made;
    std::string none;
    audioKnown_ = true;
    audioFormat_.reset();
    if (converter_.audio(f->streams[a]->codecpar, made, none)) audioFormat_ = made;
    else std::printf("[direct] MediaSource without sound: %s\n", none.c_str());
  }
  if (ok) {
    AVPacket* p = av_packet_alloc();
    while (av_read_frame(f, p) >= 0) {
      const AVStream* st = f->streams[p->stream_index];
      const int64_t stamp = p->pts != AV_NOPTS_VALUE ? p->pts : p->dts;
      if (stamp != AV_NOPTS_VALUE) {
        if (p->stream_index == v) converter_.videoPacket(p, st->codecpar, av_rescale_q(stamp, st->time_base, AV_TIME_BASE_Q), out);
        else if (p->stream_index == a && audioFormat_ && converter_.started()) converter_.audioPacket(p, st->codecpar, st->time_base, 0, out);
      }
      av_packet_unref(p);
    }
    av_packet_free(&p);
  }
  if (f) avformat_close_input(&f);
  av_freep(&io->buffer);
  avio_context_free(&io);
  if (!ok) {
    std::lock_guard lock(mutex_);
    error_ = why;
  }
  return ok;
}

} // namespace direct
