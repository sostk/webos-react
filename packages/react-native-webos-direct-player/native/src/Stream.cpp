// SPDX-License-Identifier: MIT
#include "Stream.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "Starfish.h"

extern "C" {
#include <libavutil/aes.h>
#include <libavutil/mem.h>
}

namespace direct {
namespace {

using Clock = std::chrono::steady_clock;

std::string partName(const Part& p) { return p.url + "@" + std::to_string(p.from) + "+" + std::to_string(p.size); }

int64_t unixNow() { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }

// "avc1.640028,mp4a.40.2" -> LG's name for its picture, "DV", or "" when it doesn't say
std::string family(const std::string& codecs) {
  static const std::pair<const char*, const char*> known[] = {{"avc1", "H264"}, {"avc3", "H264"}, {"hvc1", "H265"}, {"hev1", "H265"}, {"dvh1", "DV"}, {"dvhe", "DV"},
                                                              {"vp09", "VP9"},  {"vp9", "VP9"},   {"av01", "AV1"},  {"dav1", "?"}};
  for (auto& [code, name] : known)
    if (codecs.find(code) != std::string::npos) return name;
  return codecs.empty() || codecs.find("mp4a") == 0 ? "" : "?";
}

struct Memory {
  const std::vector<uint8_t>& bytes;
  size_t at = 0;
};

} // namespace

bool StreamSource::get(const Part& p, std::vector<uint8_t>& out) {
  if (!fetcher_->get(p.url, p.from, p.size, out, error_)) return false;
  // (a small one comes too fast, or too much at once, to tell)
  if (const double took = std::max(fetcher_->seconds, 0.005); out.size() > 100000) {
    const double now = double(out.size()) * 8 / took;
    speed_ = speed_ == 0 ? now : now < speed_ ? (speed_ + now) / 2 : speed_ * 0.7 + now * 0.3;
  }
  return true;
}

bool StreamSource::open(const std::string& uri, const Headers& headers, const TvInfo& tv, std::string& error) {
  tv_ = tv;
  uri_ = uri;
  fetcher_->headers = headers;
  std::vector<uint8_t> bytes;
  if (!fetcher_->get(uri, 0, -1, bytes, error)) return false;
  uri_ = fetcher_->url; // after redirections
  const std::string text(bytes.begin(), bytes.end());
  if (!(isHls(text) ? parseHls(text, uri_, manifest_, error) : parseDash(text, uri_, unixNow(), manifest_, error))) return false;
  if (manifest_.isProtected) {
    error = "the stream is copy-protected (DRM)";
    return false;
  }
  chooseVideo();
  if (manifest_.video.empty()) {
    error = "the TV can't show any version of this stream";
    return false;
  }
  Track v;
  v.type = "video";
  const Rendition& best = manifest_.video.back();
  v.codec = family(best.codecs);
  v.width = best.width;
  v.height = best.height;
  v.frameRate = best.rate;
  tracks_.push_back(v);
  const std::string audioGroup = best.audioGroup, textGroup = best.textGroup;
  int id = 1;
  for (size_t i = 0; i < manifest_.audio.size(); ++i) {
    const Group& g = manifest_.audio[i];
    if (!manifest_.dash && g.id != audioGroup) continue;
    Track t;
    t.stream = id++;
    t.type = "audio";
    t.language = g.language;
    t.title = g.title;
    t.isDefault = g.isDefault;
    t.channels = g.channels;
    t.codec = g.renditions.empty() ? "" : g.renditions[0].codecs;
    audioTracks_.push_back(int(i));
    tracks_.push_back(t);
  }
  if (audioTracks_.empty()) { // the sound is with the picture
    Track t;
    t.stream = id++;
    t.type = "audio";
    audioTracks_.push_back(-1);
    tracks_.push_back(t);
  }
  id = 1000;
  for (size_t i = 0; i < manifest_.text.size(); ++i) {
    const Group& g = manifest_.text[i];
    if (manifest_.dash ? g.mime != "text/vtt" : g.id != textGroup) continue;
    Track t;
    t.stream = id++;
    t.type = "text";
    t.codec = "webvtt";
    t.language = g.language;
    t.title = g.title;
    t.isDefault = g.isDefault;
    textTracks_.push_back(int(i));
    tracks_.push_back(t);
  }
  video_.from = &manifest_.video;
  // start small, with what most connections manage
  for (size_t i = 0; i < manifest_.video.size(); ++i)
    if (manifest_.video[i].bandwidth <= 5000000) video_.current = i;
  Rendition& first = manifest_.video[video_.current];
  if (!ready(first)) {
    error = error_;
    return false;
  }
  if (!manifest_.dash) {
    manifest_.live = first.live;
    if (!first.live) manifest_.duration = first.segments.back().start + first.segments.back().duration;
  }
  duration_ = manifest_.live ? kNone : manifest_.duration;
  if (manifest_.live) {
    if (manifest_.dash) { // times since it began, perhaps years ago: from here instead
      base_ = first.segments.front().start;
      for (Rendition& r : manifest_.video) for (Segment& s : r.segments) s.start -= base_, s.offset -= base_;
      for (auto* groups : {&manifest_.audio, &manifest_.text})
        for (Group& g : *groups) for (Rendition& r : g.renditions) for (Segment& s : r.segments) s.start -= base_, s.offset -= base_;
    }
    const auto& all = first.segments;
    begin_ = all[all.size() > 3 ? all.size() - 3 : 0].start;
  }
  at_ = begin_;
  std::printf("[direct] %s%s: %zu pictures up to %dx%d, %zu sounds, %zu subtitles\n", manifest_.live ? "live " : "", manifest_.dash ? "DASH" : "HLS", manifest_.video.size(), best.width, best.height,
              audioTracks_.size(), textTracks_.size());
  return true;
}

// Keeps the versions the TV can show, of one kind (the decoder keeps its codec), smallest first.
void StreamSource::chooseVideo() {
  auto& all = manifest_.video;
  auto can = [&](const Rendition& r) {
    const std::string f = family(r.codecs);
    if (f == "DV" ? !tv_.dolbyVision || !Decoder::decodes("H265") : !f.empty() && !Decoder::decodes(f.c_str())) return false;
    const int most = limits_.height > 0 ? limits_.height : tv_.uhd ? 2160 : 1080;
    return r.height <= most && (limits_.bitrate <= 0 || r.bandwidth <= limits_.bitrate);
  };
  // without any within the app's limits, the smallest
  std::vector<Rendition> kept;
  for (Rendition& r : all)
    if (can(r)) kept.push_back(r);
  if (kept.empty()) {
    limits_ = {};
    for (Rendition& r : all)
      if (can(r)) kept.push_back(r);
    std::sort(kept.begin(), kept.end(), [](auto& a, auto& b) { return a.bandwidth < b.bandwidth; });
    if (kept.size() > 1) kept.resize(1);
  }
  all = std::move(kept);
  if (all.empty()) return;
  // pictures, not versions with sound only
  if (std::any_of(all.begin(), all.end(), [](auto& r) { return r.height > 0; }))
    all.erase(std::remove_if(all.begin(), all.end(), [](auto& r) { return r.height == 0; }), all.end());
  const Rendition best = *std::max_element(all.begin(), all.end(), [](auto& a, auto& b) {
    auto score = [](const Rendition& r) {
      const std::string f = family(r.codecs);
      return std::make_pair(r.height, f == "DV" ? 4 : f == "H265" ? 3 : f == "AV1" ? 2 : 1);
    };
    const auto x = score(a), y = score(b);
    return x != y ? x < y : a.bandwidth < b.bandwidth;
  });
  all.erase(std::remove_if(all.begin(), all.end(), [&](auto& r) { return family(r.codecs) != family(best.codecs) || r.audioGroup != best.audioGroup; }), all.end());
  std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.bandwidth < b.bandwidth; });
}

void StreamSource::pickLanes(int audio) {
  size_t n = 0;
  if (audio >= 1 && size_t(audio) <= audioTracks_.size()) {
    n = size_t(audio - 1);
  } else {
    for (size_t i = audioTracks_.size(); i-- > 0;)
      if (audioTracks_[i] >= 0 && manifest_.audio[size_t(audioTracks_[i])].isDefault) n = i;
  }
  audio_ = int(n) + 1;
  sound_ = {};
  const int group = audioTracks_[n];
  if (group < 0 || manifest_.audio[size_t(group)].renditions.empty()) return;
  sound_.from = &manifest_.audio[size_t(group)].renditions;
  auto& all = *sound_.from;
  for (size_t i = 0; i < all.size(); ++i)
    if (all[i].bandwidth <= 700000 && all[i].bandwidth >= all[sound_.current].bandwidth) sound_.current = i;
}

bool StreamSource::ready(Rendition& r) {
  if (r.loaded) return true;
  std::vector<uint8_t> bytes;
  if (r.index.size > 0) {
    if (!get(r.index, bytes)) return false;
    if (parseDashIndex(bytes, r)) return true;
    error_ = "the stream's index could not be read";
    return false;
  }
  if (!fetcher_->get(r.playlist, 0, -1, bytes, error_)) return false;
  int64_t target = 0;
  const bool ok = parseHlsMedia(std::string(bytes.begin(), bytes.end()), fetcher_->url, r, target, error_);
  if (target > 0) manifest_.refresh = std::max<int64_t>(1000000, target / 2);
  if (!ok || !r.live) return ok;
  // another version of a live stream: the same times as the one being played
  const auto& mine = manifest_.video[video_.current];
  if (&mine != &r && mine.loaded && !mine.segments.empty()) {
    const int64_t shift = mine.segments.front().start - r.segments.front().start - (mine.segments.front().number - r.segments.front().number) * r.segments.front().duration;
    for (Segment& s : r.segments) s.start += shift;
    for (Segment& s : r.segments)
      for (const Segment& m : mine.segments)
        if (m.number == s.number) s.start = m.start;
  }
  return ok;
}

bool StreamSource::refresh(Lane& lane) {
  const auto since = Clock::now() - refreshed_;
  if (since < std::chrono::microseconds(manifest_.refresh)) {
    fetcher_->wait(std::min<int64_t>(250, manifest_.refresh / 1000));
    return true;
  }
  refreshed_ = Clock::now();
  std::vector<uint8_t> bytes;
  std::string why;
  if (!manifest_.dash) {
    for (Lane* l : {&lane, &video_, &sound_}) {
      if (!l->from || (l != &lane && l->from == lane.from)) continue;
      Rendition& r = (*l->from)[l->current];
      int64_t target = 0;
      if (!fetcher_->get(r.playlist, 0, -1, bytes, why)) continue; // again later
      parseHlsMedia(std::string(bytes.begin(), bytes.end()), fetcher_->url, r, target, why);
    }
    return true;
  }
  Manifest now;
  if (!fetcher_->get(uri_, 0, -1, bytes, why) || !parseDash(std::string(bytes.begin(), bytes.end()), uri_, unixNow(), now, why)) return true;
  auto renew = [&](Rendition& old, const std::vector<Rendition>& from) {
    for (const Rendition& r : from)
      if (r.bandwidth == old.bandwidth && r.codecs == old.codecs && r.loaded) {
        old.segments = r.segments;
        for (Segment& s : old.segments) s.start -= base_, s.offset -= base_;
        return;
      }
  };
  for (Rendition& r : manifest_.video) renew(r, now.video);
  for (size_t i = 0; i < manifest_.audio.size() && i < now.audio.size(); ++i)
    for (Rendition& r : manifest_.audio[i].renditions) renew(r, now.audio[i].renditions);
  if (!now.live) manifest_.live = false;
  return true;
}

StreamSource::Loaded StreamSource::find(Lane& lane, Segment& out) {
  Rendition& r = (*lane.from)[lane.current];
  if (!ready(r)) return Loaded::Failed;
  for (const Segment& s : r.segments) {
    // after a seek the one it is in; going on, the next (another version's may not start at the same time)
    if (lane.jumped ? s.start + s.duration > lane.next : s.start + s.duration / 2 > lane.next) {
      out = s;
      return Loaded::Yes;
    }
  }
  if (lane.jumped && !r.segments.empty() && !manifest_.live) {
    out = r.segments.back();
    return Loaded::Yes;
  }
  if (!manifest_.live || (!manifest_.dash && !r.live)) return Loaded::End;
  refresh(lane);
  return Loaded::Later;
}

bool StreamSource::segment(const Segment& s, std::vector<uint8_t>& out) {
  out.clear();
  if (!s.init.url.empty()) {
    auto& init = inits_[partName(s.init)];
    if (init.empty() && !get(s.init, init)) return false;
    out = init;
  }
  std::vector<uint8_t> data;
  if (!get(s.data, data)) return false;
  if (!s.key.empty()) {
    auto& key = keys_[s.key];
    if (key.empty() && !get({s.key}, key)) return false;
    if (key.size() != 16 || data.size() % 16 != 0 || data.empty()) {
      error_ = "the stream could not be decrypted";
      return false;
    }
    AVAES* aes = av_aes_alloc();
    std::string iv = s.iv;
    av_aes_init(aes, key.data(), 128, 1);
    av_aes_crypt(aes, data.data(), data.data(), int(data.size() / 16), reinterpret_cast<uint8_t*>(iv.data()), 1);
    av_free(aes);
    if (data.back() >= 1 && data.back() <= 16) data.resize(data.size() - data.back());
  }
  out.insert(out.end(), data.begin(), data.end());
  return true;
}

bool StreamSource::demux(const std::vector<uint8_t>& bytes, Kind kind, const Segment& s, const Rendition& r, std::deque<Packet>& out) {
  Memory memory{bytes};
  constexpr int kSize = 32 << 10;
  AVIOContext* io = avio_alloc_context(static_cast<uint8_t*>(av_malloc(kSize)), kSize, 0, &memory,
    [](void* p, uint8_t* to, int size) -> int {
      auto& m = *static_cast<Memory*>(p);
      const size_t n = std::min(size_t(size), m.bytes.size() - m.at);
      if (n == 0) return AVERROR_EOF;
      std::memcpy(to, m.bytes.data() + m.at, n);
      m.at += n;
      return int(n);
    }, nullptr,
    [](void* p, int64_t to, int whence) -> int64_t {
      auto& m = *static_cast<Memory*>(p);
      if (whence & AVSEEK_SIZE) return int64_t(m.bytes.size());
      if (to < 0 || to > int64_t(m.bytes.size())) return AVERROR(EINVAL);
      m.at = size_t(to);
      return to;
    });
  AVFormatContext* f = avformat_alloc_context();
  f->pb = io;
  f->probesize = 2 << 20;
  f->max_analyze_duration = 500000;
  int result = avformat_open_input(&f, "", nullptr, nullptr); // (frees f if it fails)
  const bool ts = result >= 0 && std::strcmp(f->iformat->name, "mpegts") == 0;
  const bool bare = result >= 0 && !ts && !std::strstr(f->iformat->name, "mp4") && !std::strstr(f->iformat->name, "matroska"); // just sound
  if (result >= 0 && (ts || bare || std::strstr(f->iformat->name, "matroska"))) result = avformat_find_stream_info(f, nullptr);
  int v = -1, a = -1;
  bool ok = result >= 0;
  if (!ok) {
    error_ = "a piece of the stream could not be read: " + problem(result);
  } else {
    if (kind == Kind::Video) {
      v = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
      if (!sound_.from) a = av_find_best_stream(f, AVMEDIA_TYPE_AUDIO, -1, v, nullptr, 0);
      if (v < 0) {
        ok = false;
        error_ = "there is no video in the stream";
      }
    } else {
      a = av_find_best_stream(f, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    }
  }
  if (ok && v >= 0) {
    AVRational rate = av_guess_frame_rate(f, f->streams[v], nullptr);
    if (r.rate > 0) rate = av_d2q(r.rate, 100000);
    VideoFormat made;
    ok = converter_.video(f->streams[v]->codecpar, rate, tv_, made, error_);
    if (made.width == 0) made.width = r.width, made.height = r.height;
    if (ok) videoFormat_ = made;
  }
  if (ok && a >= 0 && !audioKnown_) {
    AudioFormat made;
    std::string why;
    audioKnown_ = true;
    audioFormat_.reset();
    if (converter_.audio(f->streams[a]->codecpar, made, why)) audioFormat_ = made;
    else std::printf("[direct] no sound: %s\n", why.c_str());
  }
  if (ok) {
    std::vector<AVPacket*> packets;
    AVPacket* p = av_packet_alloc();
    int64_t first = kNone; // the earliest time in it
    while (av_read_frame(f, p) >= 0) {
      const int64_t stamp = p->pts != AV_NOPTS_VALUE ? p->pts : p->dts;
      if ((p->stream_index != v && p->stream_index != a) || stamp == AV_NOPTS_VALUE) {
        av_packet_unref(p);
        continue;
      }
      const int64_t t = av_rescale_q(stamp, f->streams[p->stream_index]->time_base, AV_TIME_BASE_Q);
      if ((p->stream_index == v || v < 0) && (first == kNone || t < first)) first = t;
      packets.push_back(p);
      p = av_packet_alloc();
    }
    av_packet_free(&p);
    int64_t offset = s.offset;
    if (offset == kNone) {
      if (bare) { // sound without times of its own, but for a tag that says when it starts
        offset = s.start - (first == kNone ? 0 : first);
        static const char mark[] = "com.apple.streaming.transportStreamTimestamp";
        auto end = bytes.begin() + std::min<ptrdiff_t>(512, ptrdiff_t(bytes.size()));
        auto at = std::search(bytes.begin(), end, mark, mark + sizeof mark); // (with its 0)
        if (end - at >= ptrdiff_t(sizeof mark) + 8 && offsets_.count(s.stretch)) {
          uint64_t ticks = 0;
          for (int i = 0; i < 8; ++i) ticks = ticks << 8 | at[ptrdiff_t(sizeof mark) + i];
          offset = offsets_[s.stretch] + int64_t((ticks & 0x1FFFFFFFF) * 100 / 9) - (first == kNone ? 0 : first);
        }
      } else if (auto known = offsets_.find(s.stretch); known != offsets_.end()) {
        offset = known->second;
        // the clock of a stream inside went round (26.5 hours)
        while (first != kNone && first + offset < s.start - 47000LL * 1000000) offset += 95443717688LL;
      } else {
        offset = first == kNone ? 0 : s.start - first;
        if (first != kNone && kind == Kind::Video) offsets_[s.stretch] = offset;
      }
    }
    for (AVPacket* q : packets) {
      const AVStream* st = f->streams[q->stream_index];
      const int64_t stamp = q->pts != AV_NOPTS_VALUE ? q->pts : q->dts;
      if (q->stream_index == v) converter_.videoPacket(q, st->codecpar, av_rescale_q(stamp, st->time_base, AV_TIME_BASE_Q) + offset, out);
      else if (audioFormat_ && converter_.started()) converter_.audioPacket(q, st->codecpar, st->time_base, offset, out);
      av_packet_free(&q);
    }
  }
  if (f) avformat_close_input(&f);
  av_freep(&io->buffer);
  avio_context_free(&io);
  return ok;
}

StreamSource::Loaded StreamSource::load(Lane& lane, Kind kind, std::deque<Packet>& out) {
  if (kind == Kind::Video && speed_ > 0) {
    size_t best = 0;
    for (size_t i = 0; i < lane.from->size(); ++i)
      if (double((*lane.from)[i].bandwidth) <= speed_ * 0.7) best = i;
    if (best != lane.current && ready((*lane.from)[best])) {
      const Rendition &a = (*lane.from)[lane.current], &b = (*lane.from)[best];
      std::printf("[direct] %.1f Mbit/s: %dx%d (%.1f) -> %dx%d (%.1f)\n", speed_ / 1e6, a.width, a.height, double(a.bandwidth) / 1e6, b.width, b.height, double(b.bandwidth) / 1e6);
      lane.current = best;
    }
  }
  Segment s;
  if (const Loaded l = find(lane, s); l != Loaded::Yes) return l;
  auto& bytes = cached_[kind == Kind::Audio];
  auto& part = cachedPart_[kind == Kind::Audio];
  if (!(part == s.data) || bytes.empty()) {
    part = {};
    if (!segment(s, bytes)) {
      // the version may be missing a piece: a smaller one, before giving up
      if (kind == Kind::Video && lane.current > 0 && !fetcher_->cancelled()) {
        std::printf("[direct] %s: a smaller version\n", error_.c_str());
        lane.from->erase(lane.from->begin() + long(lane.current));
        --lane.current;
        return Loaded::Later;
      }
      return Loaded::Failed;
    }
    part = s.data;
  }
  if (!demux(bytes, kind, s, (*lane.from)[lane.current], out)) return Loaded::Failed;
  if (kind == Kind::Video && lane.jumped && sound_.from) { // the sound from where the picture is
    sound_.next = s.start;
    sound_.jumped = true;
  }
  lane.jumped = false;
  lane.next = s.start + s.duration;
  return Loaded::Yes;
}

StreamSource::Loaded StreamSource::loadText() {
  Segment s;
  if (const Loaded l = find(text_, s); l != Loaded::Yes) return l;
  text_.jumped = false;
  text_.next = s.start + std::max<int64_t>(s.duration, 1000000);
  std::vector<uint8_t> bytes;
  if (!segment(s, bytes)) return Loaded::Yes; // subtitles aren't worth stopping for
  int64_t map;
  const auto captions = parseVtt(std::string(bytes.begin(), bytes.end()), map);
  int64_t offset = s.offset != kNone ? s.offset : 0;
  if (map != kNone && s.offset == kNone) {
    auto known = offsets_.find(s.stretch);
    offset = known == offsets_.end() ? 0 : map + known->second;
  }
  for (const Caption& c : captions) cues_.add(textNow_, c.from + offset, c.to + offset, c.text);
  if (s.duration <= 0) text_.end = true; // all in one file
  return Loaded::Yes;
}

bool StreamSource::select(int audio, Format& f, std::string& error) {
  pickLanes(audio);
  audioKnown_ = false;
  audioFormat_.reset();
  converter_.noAudio();
  seek(at_);
  // a first piece of each, to see what they are
  std::deque<Packet> seen;
  for (Lane* l : {&video_, &sound_}) {
    if (!l->from) continue;
    for (Loaded r = Loaded::Later; r != Loaded::Yes;) {
      r = load(*l, l == &video_ ? Kind::Video : Kind::Audio, seen);
      if (r == Loaded::Failed || r == Loaded::End || fetcher_->cancelled()) {
        error = error_.empty() ? "the stream is empty" : error_;
        return false;
      }
    }
  }
  f = {};
  f.video = videoFormat_;
  f.audio = audioFormat_;
  seek(at_);
  return true;
}

bool StreamSource::seek(int64_t to) {
  at_ = to;
  if (manifest_.live && video_.from) { // within what there still is
    const Rendition& r = (*video_.from)[video_.current];
    if (r.loaded && !r.segments.empty()) to = std::clamp(to, r.segments.front().start, r.segments.back().start);
  }
  for (Lane* l : {&video_, &sound_, &text_}) {
    l->next = to;
    l->jumped = true;
    l->end = false;
  }
  converter_.flush();
  return true;
}

Source::Read StreamSource::read(std::deque<Packet>& out) {
  if (const int want = textWanted_; want != textNow_) {
    textNow_ = want;
    text_ = {};
    if (want >= 1000 && size_t(want - 1000) < textTracks_.size()) {
      text_.from = &manifest_.text[size_t(textTracks_[size_t(want - 1000)])].renditions;
      text_.next = std::max<int64_t>(0, video_.next - 30000000); // what is queued wants them too
    }
  }
  if (text_.from && !text_.end && !video_.jumped && text_.next < video_.next) {
    const Loaded l = loadText();
    if (l == Loaded::End || l == Loaded::Failed) text_.end = true;
    return Read::Nothing;
  }
  const bool sound = sound_.from && !sound_.end && !video_.jumped && (video_.end || sound_.next < video_.next);
  Lane& lane = sound ? sound_ : video_;
  if (lane.end) return Read::End;
  switch (load(lane, sound ? Kind::Audio : Kind::Video, out)) {
    case Loaded::Yes: return out.empty() ? Read::Nothing : Read::Packets;
    case Loaded::Later: return Read::Nothing;
    case Loaded::End: lane.end = true; return Read::Nothing;
    default: return Read::Failed;
  }
}

} // namespace direct
