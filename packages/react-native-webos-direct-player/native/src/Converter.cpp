// SPDX-License-Identifier: MIT
#include "Converter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/dovi_meta.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/opt.h>
}
#include <nlohmann/json.hpp>

namespace direct {
namespace {

using nlohmann::json;



const char* audioCodec(AVCodecID id) { // taken as it is
  switch (id) {
    case AV_CODEC_ID_AAC: return "AAC";
    case AV_CODEC_ID_AC3: return "AC3";
    case AV_CODEC_ID_EAC3: return "AC3 PLUS";
    default: return nullptr;
  }
}

// LG's setHdrInfo message. Only with the mastering display's values: some TVs fail without them.
std::string hdrMessage(const AVCodecParameters* p) {
  const bool pq = p->color_trc == AVCOL_TRC_SMPTE2084;
  if (!pq && p->color_trc != AVCOL_TRC_ARIB_STD_B67) return {};
  json sei = json::object();
  auto scaled = [](AVRational v, int by) { return std::llround(av_q2d(v) * by); };
  if (auto* d = av_packet_side_data_get(p->coded_side_data, p->nb_coded_side_data, AV_PKT_DATA_MASTERING_DISPLAY_METADATA)) {
    auto* m = reinterpret_cast<const AVMasteringDisplayMetadata*>(d->data);
    if (m->has_primaries) {
      static const int order[] = {1, 2, 0}; // green, blue, red
      for (int i = 0; i < 3; ++i) {
        sei["displayPrimariesX" + std::to_string(i)] = scaled(m->display_primaries[order[i]][0], 50000);
        sei["displayPrimariesY" + std::to_string(i)] = scaled(m->display_primaries[order[i]][1], 50000);
      }
      sei["whitePointX"] = scaled(m->white_point[0], 50000);
      sei["whitePointY"] = scaled(m->white_point[1], 50000);
    }
    if (m->has_luminance) {
      sei["minDisplayMasteringLuminance"] = scaled(m->min_luminance, 10000);
      sei["maxDisplayMasteringLuminance"] = scaled(m->max_luminance, 10000);
    }
  }
  if (sei.empty()) return {};
  if (auto* d = av_packet_side_data_get(p->coded_side_data, p->nb_coded_side_data, AV_PKT_DATA_CONTENT_LIGHT_LEVEL)) {
    auto* c = reinterpret_cast<const AVContentLightMetadata*>(d->data);
    sei["maxContentLightLevel"] = c->MaxCLL;
    sei["maxPicAverageLightLevel"] = c->MaxFALL;
  }
  return json{{"hdrType", pq ? "HDR10" : "HLG"}, {"sei", sei},
              {"vui", {{"transferCharacteristics", int(p->color_trc)}, {"colorPrimaries", int(p->color_primaries)}, {"matrixCoeffs", int(p->color_space)},
                       {"videoFullRangeFlag", p->color_range == AVCOL_RANGE_JPEG}}}}.dump();
}

// An AAC frame's ADTS header, from the stream's AudioSpecificConfig
std::vector<uint8_t> adts(const AVCodecParameters* p, size_t payload) {
  if (p->extradata_size < 2) return {}; // has them already
  const uint8_t* c = p->extradata;
  const unsigned type = c[0] >> 3, rate = (c[0] & 7u) << 1 | c[1] >> 7, channels = c[1] >> 3 & 15;
  const unsigned profile = type >= 1 && type <= 4 ? type - 1 : 1, size = unsigned(payload) + 7;
  return {0xFF, 0xF1, uint8_t(profile << 6 | rate << 2 | channels >> 2), uint8_t((channels & 3) << 6 | size >> 11), uint8_t(size >> 3),
          uint8_t((size & 7) << 5 | 0x1F), 0xFC};
}

} // namespace

std::string problem(int code) {
  char text[AV_ERROR_MAX_STRING_SIZE] = "";
  av_strerror(code, text, sizeof text);
  return text;
}

const char* videoCodec(AVCodecID id) {
  switch (id) {
    case AV_CODEC_ID_H264: return "H264";
    case AV_CODEC_ID_HEVC: return "H265";
    case AV_CODEC_ID_VP9: return "VP9";
    case AV_CODEC_ID_AV1: return "AV1";
    default: return nullptr;
  }
}

bool isText(AVCodecID id) {
  const AVCodecDescriptor* d = avcodec_descriptor_get(id);
  return d && d->props & AV_CODEC_PROP_TEXT_SUB;
}

std::string words(const char* ass) {
  for (int commas = 0; *ass && commas < 8; ++ass) commas += *ass == ',';
  std::string out;
  for (bool styling = false; *ass; ++ass) {
    if (*ass == '{') styling = true;
    else if (*ass == '}') styling = false;
    else if (styling) continue;
    else if (ass[0] == '\\' && (ass[1] == 'N' || ass[1] == 'n')) { out += '\n'; ++ass; }
    else if (ass[0] == '\\' && ass[1] == 'h') { out += ' '; ++ass; }
    else if (*ass != '\r') out += *ass;
  }
  while (!out.empty() && out.back() == '\n') out.pop_back();
  return out;
}


bool Converter::video(const AVCodecParameters* p, AVRational rate, const TvInfo& tv, VideoFormat& v, std::string& error) {
  const char* codec = videoCodec(p->codec_id);
  if (!codec) {
    error = std::string("the TV has no decoder for ") + avcodec_get_name(p->codec_id) + " video";
    return false;
  }
  v = {};
  v.codec = codec;
  v.width = p->width;
  v.height = p->height;
  if (rate.num > 0 && rate.den > 0 && av_q2d(rate) <= 120) {
    av_reduce(&rate.num, &rate.den, rate.num, rate.den, 240000);
    v.rateNum = rate.num;
    v.rateDen = rate.den;
  }
  v.hdr = hdrMessage(p);
  nal_ = NalStream(p->codec_id == AV_CODEC_ID_HEVC, p->extradata, size_t(p->extradata_size));
  if (auto* d = av_packet_side_data_get(p->coded_side_data, p->nb_coded_side_data, AV_PKT_DATA_DOVI_CONF)) {
    auto* dv = reinterpret_cast<const AVDOVIDecoderConfigurationRecord*>(d->data);
    if (dv->dv_profile == 7 && p->codec_id == AV_CODEC_ID_HEVC) {
      nal_.convertDolbyVision(); // (also with no conversion: it leaves the plain HDR10 picture)
      if (NalStream::canConvert()) v.dolbyVision = 8;
    } else if (!dv->el_present_flag && (dv->dv_profile == 5 || dv->dv_profile == 8 || dv->dv_profile == 9)) {
      v.dolbyVision = dv->dv_profile; // the kinds LG's decoders take (docs/notes.md): others are played as what is under them
    }
    // nothing under it: Dolby's own colours
    const bool only = dv->dv_profile == 5 || ((dv->dv_profile == 10 || dv->dv_profile == 20) && dv->dv_bl_signal_compatibility_id == 0);
    if (only && !(tv.dolbyVision && v.dolbyVision >= 0)) {
      error = "this video is only in Dolby Vision (profile " + std::to_string(dv->dv_profile) + "), which can't be played on this TV";
      return false;
    }
  }
  return true;
}

bool Converter::audio(const AVCodecParameters* p, AudioFormat& made, std::string& error) {
  closeAudio();
  made = {};
  made.channels = p->ch_layout.nb_channels;
  made.rate = p->sample_rate;
  const char* name = audioCodec(p->codec_id);
  if (!name || speed_ != 1) return openEncoder(p, made, error);
  made.codec = name;
  made.atmos = p->codec_id == AV_CODEC_ID_EAC3 && p->profile == AV_PROFILE_EAC3_DDP_ATMOS;
  return true;
}

void Converter::flush() {
  needKey_ = true;
  if (!decoder_) return;
  avcodec_flush_buffers(decoder_);
  av_audio_fifo_reset(fifo_);
  swr_free(&resampler_);
  anchor_ = kNone;
}

bool Converter::videoPacket(const AVPacket* from, const AVCodecParameters* c, int64_t pts, std::deque<Packet>& out) {
  Packet p;
  p.pts = pts;
  p.key = from->flags & AV_PKT_FLAG_KEY;
  if (pts == kNone || (needKey_ && !p.key)) return false;
  needKey_ = false;
  const uint8_t* d = from->data;
  const size_t size = size_t(from->size);
  if (c->codec_id == AV_CODEC_ID_H264 || c->codec_id == AV_CODEC_ID_HEVC) {
    p.data = nal_.packet(d, size, p.key);
  } else {
    if (c->codec_id == AV_CODEC_ID_AV1) { // a temporal delimiter, and the sequence header with each key picture
      if (size < 2 || d[0] != 0x12) p.data = {0x12, 0x00};
      if (p.key && c->extradata_size > 4) p.data.insert(p.data.end(), c->extradata + 4, c->extradata + c->extradata_size);
    }
    p.data.insert(p.data.end(), d, d + size);
  }
  out.push_back(std::move(p));
  return true;
}

void Converter::audioPacket(const AVPacket* from, const AVCodecParameters* c, AVRational timeBase, int64_t offset, std::deque<Packet>& out) {
  if (decoder_) return convertAudio(from, timeBase, offset, out);
  const int64_t stamp = from->pts != AV_NOPTS_VALUE ? from->pts : from->dts;
  if (stamp == AV_NOPTS_VALUE) return;
  Packet p;
  p.kind = Kind::Audio;
  p.pts = av_rescale_q(stamp, timeBase, AV_TIME_BASE_Q) + offset;
  if (c->codec_id == AV_CODEC_ID_AAC) p.data = adts(c, size_t(from->size));
  p.data.insert(p.data.end(), from->data, from->data + from->size);
  out.push_back(std::move(p));
}

bool Converter::openEncoder(const AVCodecParameters* p, AudioFormat& made, std::string& error) {
  const AVCodec *from = avcodec_find_decoder(p->codec_id), *to = avcodec_find_encoder(AV_CODEC_ID_AC3);
  error = std::string("there is no decoder for ") + avcodec_get_name(p->codec_id) + " sound";
  if (!from || !to) return false;
  decoder_ = avcodec_alloc_context3(from);
  avcodec_parameters_to_context(decoder_, p);
  if (avcodec_open2(decoder_, from, nullptr) < 0) {
    closeAudio();
    return false;
  }
  const int channels = p->ch_layout.nb_channels;
  channels_ = channels >= 5 ? 6 : channels == 1 ? 1 : 2;
  rate_ = p->sample_rate % 44100 == 0 ? 44100 : 48000;
  const bool pcm = lossless_ && channels_ <= 2;
  if (pcm) {
    frame_ = 1024;
  } else {
    encoder_ = avcodec_alloc_context3(to);
    av_channel_layout_default(&encoder_->ch_layout, channels_);
    if (channels_ == 6) {
      av_channel_layout_uninit(&encoder_->ch_layout);
      encoder_->ch_layout = AV_CHANNEL_LAYOUT_5POINT1;
    }
    encoder_->sample_rate = rate_;
    encoder_->sample_fmt = AV_SAMPLE_FMT_FLTP;
    encoder_->bit_rate = channels_ == 6 ? 640000 : 384000;
    encoder_->time_base = {1, rate_};
    if (avcodec_open2(encoder_, to, nullptr) < 0) {
      error = "the sound could not be converted";
      closeAudio();
      return false;
    }
    frame_ = encoder_->frame_size;
  }
  fifo_ = av_audio_fifo_alloc(AV_SAMPLE_FMT_FLTP, channels_, frame_ * 4);
  decoded_ = av_frame_alloc();
  block_ = av_frame_alloc();
  made.codec = pcm ? "PCM" : "AC3";
  made.channels = channels_;
  made.rate = rate_;
  std::printf("[direct] sound: %s %d channels %d Hz, made into %s %d channels %d Hz, speed %.2f\n", avcodec_get_name(p->codec_id), channels, p->sample_rate, made.codec.c_str(), channels_, rate_, speed_);
  return true;
}

void Converter::closeAudio() {
  avcodec_free_context(&decoder_);
  avcodec_free_context(&encoder_);
  swr_free(&resampler_);
  if (fifo_) av_audio_fifo_free(fifo_);
  fifo_ = nullptr;
  av_frame_free(&decoded_);
  av_frame_free(&block_);
  anchor_ = kNone;
}

void Converter::convertAudio(const AVPacket* p, AVRational timeBase, int64_t offset, std::deque<Packet>& out) {
  if (avcodec_send_packet(decoder_, p) < 0) return; // a damaged one: carry on with the next
  while (avcodec_receive_frame(decoder_, decoded_) == 0) {
    if (!resampler_) { // the first frame knows the layout the file may not state
      AVChannelLayout in{}, to{};
      if (decoded_->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) av_channel_layout_default(&in, decoded_->ch_layout.nb_channels);
      else av_channel_layout_copy(&in, &decoded_->ch_layout);
      if (encoder_) av_channel_layout_copy(&to, &encoder_->ch_layout);
      else av_channel_layout_default(&to, channels_);
      swr_alloc_set_opts2(&resampler_, &to, AV_SAMPLE_FMT_FLTP, rate_, &in, AVSampleFormat(decoded_->format), decoded_->sample_rate, 0, nullptr);
      av_channel_layout_uninit(&in);
      av_channel_layout_uninit(&to);
      if (!resampler_ || swr_init(resampler_) < 0) {
        swr_free(&resampler_);
        av_frame_unref(decoded_);
        return;
      }
    }
    const int64_t stamp = decoded_->best_effort_timestamp;
    if (stamp != AV_NOPTS_VALUE) { // the first, or a gap in the sound: its time starts again here
      const int64_t here = av_rescale_q(stamp, timeBase, AV_TIME_BASE_Q) + offset - swr_get_delay(resampler_, 1000000);
      if (anchor_ == kNone || std::llabs(anchor_ + samplesIn_ * 1000000 / rate_ - here) > 100000) {
        av_audio_fifo_reset(fifo_);
        stretch_.start(channels_, rate_, speed_);
        anchor_ = here;
        samplesIn_ = samplesOut_ = 0;
      }
    }
    const int room = swr_get_out_samples(resampler_, decoded_->nb_samples);
    uint8_t* planes[8] = {};
    if (anchor_ != kNone && room > 0 && av_samples_alloc(planes, nullptr, channels_, room, AV_SAMPLE_FMT_FLTP, 0) >= 0) {
      const int n = swr_convert(resampler_, planes, room, const_cast<const uint8_t**>(decoded_->extended_data), decoded_->nb_samples);
      if (n > 0) samplesIn_ += n;
      if (n > 0 && speed_ == 1) {
        av_audio_fifo_write(fifo_, reinterpret_cast<void**>(planes), n);
      } else if (n > 0) {
        std::vector<std::vector<float>> made;
        stretch_.process(reinterpret_cast<const float* const*>(planes), size_t(n), made);
        void* to[8] = {};
        for (size_t c = 0; c < made.size(); ++c) to[c] = made[c].data();
        if (!made[0].empty()) av_audio_fifo_write(fifo_, to, int(made[0].size()));
      }
      av_freep(&planes[0]);
    }
    av_frame_unref(decoded_);
  }
  makePackets(out);
}

void Converter::makePackets(std::deque<Packet>& out) {
  while (anchor_ != kNone && av_audio_fifo_size(fifo_) >= frame_) {
    block_->nb_samples = frame_;
    block_->format = AV_SAMPLE_FMT_FLTP;
    block_->sample_rate = rate_;
    av_channel_layout_default(&block_->ch_layout, channels_);
    if (encoder_) av_channel_layout_copy(&block_->ch_layout, &encoder_->ch_layout);
    if (av_frame_get_buffer(block_, 0) < 0) return;
    av_audio_fifo_read(fifo_, reinterpret_cast<void**>(block_->data), frame_);
    Packet packet;
    packet.kind = Kind::Audio;
    packet.pts = anchor_ + std::llround(double(samplesOut_) * 1e6 * speed_ / rate_);
    if (encoder_) {
      AVPacket* made = av_packet_alloc();
      if (avcodec_send_frame(encoder_, block_) == 0)
        while (avcodec_receive_packet(encoder_, made) == 0) {
          packet.data.assign(made->data, made->data + made->size);
          out.push_back(packet);
          av_packet_unref(made);
        }
      av_packet_free(&made);
    } else { // 16 bits, little end first, left right left right
      packet.data.reserve(size_t(frame_ * channels_) * 2);
      for (int i = 0; i < frame_; ++i)
        for (int c = 0; c < channels_; ++c) {
          const long v = std::clamp(std::lrint(reinterpret_cast<const float*>(block_->data[c])[i] * 32768.f), -32768L, 32767L);
          packet.data.push_back(uint8_t(v));
          packet.data.push_back(uint8_t(v >> 8));
        }
      out.push_back(std::move(packet));
    }
    samplesOut_ += frame_;
    av_frame_unref(block_);
  }
}

void Cues::add(int stream, int64_t from, int64_t to, std::string text) {
  if (text.empty()) return;
  std::lock_guard lock(mutex_);
  auto& all = cues_[stream];
  for (const Cue& c : all)
    if (c.from == from && c.text == text) return; // read again after a seek back
  all.push_back({from, to, std::move(text)});
}

std::string Cues::at(int stream, int64_t now) const {
  std::lock_guard lock(mutex_);
  std::string out;
  if (auto it = cues_.find(stream); it != cues_.end())
    for (const Cue& c : it->second)
      if (c.from <= now && now < c.to) out += (out.empty() ? "" : "\n") + c.text;
  return out;
}

} // namespace direct
