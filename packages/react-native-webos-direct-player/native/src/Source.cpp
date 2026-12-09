// SPDX-License-Identifier: MIT
#include "Source.h"

#include <cstdio>

#include "Stream.h"

namespace direct {
namespace {

constexpr int kIoSize = 64 << 10;

std::string tag(const AVStream* s, const char* name) {
  const AVDictionaryEntry* e = av_dict_get(s->metadata, name, nullptr, 0);
  return e ? e->value : "";
}

} // namespace

std::unique_ptr<Source> Source::make(const std::string& uri, const Limits& limits) {
  const std::string path = uri.substr(0, uri.find_first_of("?#"));
  auto ends = [&](const char* with) {
    const std::string w = with;
    return path.size() > w.size() && path.compare(path.size() - w.size(), w.size(), w) == 0;
  };
  if (uri.rfind("http", 0) == 0 && (ends(".m3u8") || ends(".mpd") || ends("/manifest") || uri.find("m3u8") != std::string::npos))
    return std::make_unique<StreamSource>(limits);
  return std::make_unique<FileSource>();
}

FileSource::~FileSource() {
  for (auto& [stream, context] : texts_) avcodec_free_context(&context);
  av_packet_free(&packet_);
  avformat_close_input(&file_);
  if (io_) {
    av_freep(&io_->buffer);
    avio_context_free(&io_);
  }
}

void FileSource::cancel() {
  cancelled_ = true;
  if (http_) http_->cancel();
}

int64_t FileSource::time(int64_t t, const AVStream* s) const {
  return t == AV_NOPTS_VALUE ? kNone : av_rescale_q(t, s->time_base, AV_TIME_BASE_Q) - start_;
}

bool FileSource::open(const std::string& uri, const Headers& headers, const TvInfo& tv, std::string& error) {
  tv_ = tv;
  file_ = avformat_alloc_context();
  packet_ = av_packet_alloc();
  file_->interrupt_callback = {[](void* self) -> int { return static_cast<FileSource*>(self)->cancelled_; }, this};
  std::string path = uri;
  if (uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0) {
    http_ = std::make_unique<HttpFile>(uri, headers);
    if (!http_->open(error)) return false;
    io_ = avio_alloc_context(static_cast<uint8_t*>(av_malloc(kIoSize)), kIoSize, 0, http_.get(),
      [](void* h, uint8_t* out, int size) -> int {
        const int n = static_cast<HttpFile*>(h)->read(out, size);
        return n > 0 ? n : n == 0 ? AVERROR_EOF : AVERROR(EIO);
      }, nullptr,
      [](void* h, int64_t to, int whence) -> int64_t {
        auto* f = static_cast<HttpFile*>(h);
        if (whence & AVSEEK_SIZE) return f->size() >= 0 ? f->size() : AVERROR(ENOSYS);
        if ((whence & ~AVSEEK_FORCE) != SEEK_SET) return AVERROR(EINVAL);
        const int64_t at = f->seek(to);
        return at < 0 ? AVERROR(EIO) : at;
      });
    file_->pb = io_;
    path = uri.substr(0, uri.find_first_of("?#")); // the name, a hint at the format
  } else if (uri.rfind("file://", 0) == 0) {
    path = uri.substr(7);
  }
  int r = avformat_open_input(&file_, path.c_str(), nullptr, nullptr);
  if (r < 0) {
    error = r == AVERROR_INVALIDDATA ? "not a media file this player knows" : problem(r);
    return false;
  }
  if ((r = avformat_find_stream_info(file_, nullptr)) < 0) {
    error = problem(r);
    return false;
  }
  start_ = file_->start_time == AV_NOPTS_VALUE ? 0 : file_->start_time;
  if (file_->duration > 0) duration_ = file_->duration;
  for (unsigned i = 0; i < file_->nb_streams; ++i) {
    AVStream* s = file_->streams[i];
    const AVCodecParameters* p = s->codecpar;
    Track t;
    t.stream = int(i);
    t.codec = avcodec_get_name(p->codec_id);
    t.language = tag(s, "language");
    t.title = tag(s, "title");
    t.isDefault = s->disposition & AV_DISPOSITION_DEFAULT;
    if (p->codec_type == AVMEDIA_TYPE_VIDEO && !(s->disposition & AV_DISPOSITION_ATTACHED_PIC)) {
      t.type = "video";
      t.width = p->width;
      t.height = p->height;
      t.frameRate = s->avg_frame_rate.den ? av_q2d(s->avg_frame_rate) : 0;
    } else if (p->codec_type == AVMEDIA_TYPE_AUDIO) {
      t.type = "audio";
      t.channels = p->ch_layout.nb_channels;
    } else if (p->codec_type == AVMEDIA_TYPE_SUBTITLE) {
      t.type = "text";
      t.shown = false;
      const AVCodec* c = styled_.open(int(i), p) ? (t.shown = true, nullptr) : isText(p->codec_id) ? avcodec_find_decoder(p->codec_id) : nullptr;
      if (AVCodecContext* context = c ? avcodec_alloc_context3(c) : nullptr) {
        avcodec_parameters_to_context(context, p);
        context->pkt_timebase = s->time_base;
        if (avcodec_open2(context, c, nullptr) == 0) {
          texts_[int(i)] = context;
          t.shown = true;
        } else {
          avcodec_free_context(&context);
        }
      } else if (!t.shown) {
        t.shown = pictures_.open(int(i), p, s->time_base);
      }
    } else {
      if (p->codec_type == AVMEDIA_TYPE_ATTACHMENT && (p->codec_id == AV_CODEC_ID_TTF || p->codec_id == AV_CODEC_ID_OTF)) styled_.addFont(tag(s, "filename"), p);
      continue;
    }
    tracks_.push_back(t);
  }
  return true;
}

bool FileSource::select(int audio, Format& f, std::string& error) {
  f = {};
  video_ = av_find_best_stream(file_, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  if (video_ < 0) {
    error = "there is no video in it";
    return false;
  }
  AVStream* s = file_->streams[video_];
  styled_.setVideo(s->codecpar->width, s->codecpar->height);
  if (!converter_.video(s->codecpar, av_guess_frame_rate(file_, s, nullptr), tv_, f.video, error)) return false;
  audio_ = audio >= 0 ? audio : av_find_best_stream(file_, AVMEDIA_TYPE_AUDIO, -1, video_, nullptr, 0);
  if (audio_ >= 0) {
    AudioFormat made;
    std::string why;
    if (converter_.audio(file_->streams[audio_]->codecpar, made, why)) {
      f.audio = made;
    } else if (audio >= 0) {
      error = why;
      return false;
    } else {
      std::printf("[direct] no sound: %s\n", why.c_str());
      converter_.noAudio();
      audio_ = -1;
    }
  }
  for (unsigned i = 0; i < file_->nb_streams; ++i)
    file_->streams[i]->discard = int(i) == video_ || int(i) == audio_ || texts_.count(int(i)) || pictures_.has(int(i)) || styled_.has(int(i)) ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
  converter_.flush();
  return true;
}

void FileSource::readText(const AVPacket* p, const AVStream* s) {
  AVSubtitle subtitle{};
  int got = 0;
  if (avcodec_decode_subtitle2(texts_[p->stream_index], &subtitle, &got, p) < 0 || !got) return;
  const int64_t from = time(p->pts, s);
  std::string text;
  for (unsigned i = 0; i < subtitle.num_rects; ++i)
    if (const char* ass = subtitle.rects[i]->ass) text += (text.empty() ? "" : "\n") + words(ass);
  avsubtitle_free(&subtitle);
  if (from != kNone) cues_.add(p->stream_index, from, from + (p->duration > 0 ? av_rescale_q(p->duration, s->time_base, AV_TIME_BASE_Q) : 4000000), std::move(text));
}

bool FileSource::seek(int64_t to) {
  if (avformat_seek_file(file_, -1, INT64_MIN, to + start_, to + start_, 0) < 0) return false;
  pictures_.flush();
  converter_.flush();
  return true;
}

Source::Read FileSource::read(std::deque<Packet>& out) {
  const int r = av_read_frame(file_, packet_);
  if (r == AVERROR_EOF) return Read::End;
  if (r == AVERROR(EAGAIN)) return Read::Nothing;
  if (r < 0) return Read::Failed;
  const int stream = packet_->stream_index;
  const AVStream* s = file_->streams[stream];
  if (texts_.count(stream)) readText(packet_, s);
  else if (styled_.has(stream)) styled_.add(packet_, time(packet_->pts, s), av_rescale_q(packet_->duration, s->time_base, AV_TIME_BASE_Q));
  else if (pictures_.has(stream)) pictures_.add(packet_, time(packet_->pts, s));
  else if (stream == video_) converter_.videoPacket(packet_, s->codecpar, time(packet_->pts != AV_NOPTS_VALUE ? packet_->pts : packet_->dts, s), out);
  else if (stream == audio_ && converter_.started()) converter_.audioPacket(packet_, s->codecpar, s->time_base, -start_, out);
  av_packet_unref(packet_);
  return out.empty() ? Read::Nothing : Read::Packets;
}

} // namespace direct
