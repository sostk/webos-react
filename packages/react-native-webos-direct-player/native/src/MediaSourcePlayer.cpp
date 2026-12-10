// SPDX-License-Identifier: MIT
//
// rnw_media_source_player() (react-native-webos/MediaSourcePlayer.h): a web page's MediaSource played
// by a Player on an MseSource, for react-native-webos's <WebView>.
#include <react-native-webos/MediaSourcePlayer.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#include "Mse.h"
#include "Player.h"

using direct::MseSource;
using direct::Player;

struct rnw_msp {
  MseSource* source = nullptr; // the player's
  std::unique_ptr<Player> player;
};

namespace {

// "video/mp4; codecs=\"avc1.640028, mp4a.40.2\"; width=3840; height=2160; framerate=60": a container the
// demuxer reads, codecs the TV decodes (or, for sound, that are converted for it), and a picture no
// larger than the TV decodes. Pages probe with impossible values (width=99999, eotf=catavision,
// experimental=invalid; YouTube does) to learn whether the answer means anything: those are no.
std::string trimmed(std::string v) {
  v.erase(std::remove(v.begin(), v.end(), '"'), v.end());
  v.erase(0, v.find_first_not_of(" \t"));
  v.erase(v.find_last_not_of(" \t") + 1);
  return v;
}
bool number(const std::string& v, double& out) {
  char* end = nullptr;
  out = std::strtod(v.c_str(), &end);
  return !v.empty() && end && !*end && out >= 0;
}

int supported(const char* mime) {
  if (!mime) return 0;
  std::string m(mime);
  for (char& c : m) c = char(std::tolower(static_cast<unsigned char>(c)));
  // the type, then "key=value" parameters; codecs= holds a quoted list with commas
  std::vector<std::pair<std::string, std::string>> params;
  const std::string type = trimmed(m.substr(0, m.find(';')));
  for (size_t at = m.find(';'); at != std::string::npos;) {
    size_t eq = m.find('=', at + 1);
    if (eq == std::string::npos) break;
    std::string key = trimmed(m.substr(at + 1, eq - at - 1));
    size_t end = eq + 1;
    while (end < m.size() && m[end] == ' ') end++;
    if (end < m.size() && m[end] == '"') end = m.find('"', end + 1);
    end = m.find(';', end == std::string::npos ? m.size() : end);
    params.emplace_back(key, trimmed(m.substr(eq + 1, end == std::string::npos ? std::string::npos : end - eq - 1)));
    at = end;
  }
  const bool mp4 = type == "video/mp4" || type == "audio/mp4";
  const bool webm = type == "video/webm" || type == "audio/webm";
  if (!mp4 && !webm) return 0;

  std::string video; // LG's name for the picture's codec, if any
  for (auto& [key, list] : params) {
    if (key != "codecs") continue;
    size_t from = 0;
    while (from < list.size()) {
      size_t end = list.find(',', from);
      if (end == std::string::npos) end = list.size();
      std::string c = trimmed(list.substr(from, end - from));
      from = end + 1;
      auto is = [&](const char* p) { return c.rfind(p, 0) == 0; };
      const char* v = is("avc1") || is("avc3") ? "H264" : is("hvc1") || is("hev1") ? "H265"
                    : is("vp09") || c == "vp9" || is("vp9.") || c == "vp8" ? "VP9" : is("av01") ? "AV1" : nullptr;
      if (v) {
        if (c == "vp8" || !direct::Decoder::decodes(v)) return 0;
        video = v;
      } else if (!(is("mp4a") || c == "opus" || c == "vorbis" || is("ac-3") || is("ec-3") || c == "flac")) {
        return 0;
      }
    }
  }
  int maxW = 0, maxH = 0, maxRate = 0;
  if (type.rfind("video/", 0) == 0) direct::Decoder::largest(video.empty() ? "H264" : video.c_str(), maxW, maxH, maxRate);
  for (auto& [key, value] : params) {
    double n = 0;
    if (key == "codecs") continue;
    if (key == "width" || key == "height" || key == "framerate" || key == "bitrate") {
      if (!number(value, n)) return 0;
      if (maxW && key == "width" && n > maxW) return 0;
      if (maxH && key == "height" && n > maxH) return 0;
      if (maxRate && key == "framerate" && n > maxRate) return 0;
      if (key == "bitrate" && n > 200e6) return 0;
    } else if (key == "eotf") {
      if (value != "bt709" && value != "smpte2084" && value != "arib-std-b67") return 0;
    } else if (key == "experimental") {
      if (value != "allowed") return 0;
    } else if (key == "channels") {
      if (!number(value, n) || n > 8) return 0;
    } // others (tunnelmode, decode-to-texture, ...) are left alone, as browsers do
  }
  return 1;
}

rnw_msp* create(const char* window) {
  auto* p = new rnw_msp();
  auto source = std::make_unique<MseSource>();
  p->source = source.get();
  Player::Options o;
  o.uri = "mediasource:";
  o.windowId = window ? window : "";
  o.source = std::move(source);
  p->player = std::make_unique<Player>(std::move(o));
  return p;
}

void destroy(rnw_msp* p) {
  if (!p) return;
  p->source->cancel();
  // waits for the decoder: one at a time, off the caller's thread
  std::thread([p] {
    static std::mutex one;
    std::lock_guard lock(one);
    delete p;
  }).detach();
}

int addBuffer(rnw_msp* p, const char* mime) { return p->source->addBuffer(mime ? mime : ""); }
void append(rnw_msp* p, int buffer, int init, double start, double end, const uint8_t* bytes, size_t length) {
  p->source->append(buffer, init != 0, start, end, std::vector<uint8_t>(bytes, bytes + length));
}
void remove(rnw_msp* p, int buffer, double start, double end) { p->source->remove(buffer, start, end); }
void setDuration(rnw_msp* p, double seconds) { p->source->setDuration(seconds); }
void endOfStream(rnw_msp* p, int ended) { p->source->setEnded(ended != 0); }
void play(rnw_msp* p) { p->player->play(); }
void pause(rnw_msp* p) { p->player->pause(); }
// A step forward of under half a second from where it is (hls.js steps over a small gap at the start
// this way) is played through, as browsers do: moving the TV's decoder there, from the key picture it
// has just shown, leaves it showing nothing.
void seek(rnw_msp* p, double seconds) {
  const int64_t to = int64_t(seconds * 1e6);
  const Player::Status s = p->player->status();
  const bool settled = s.state == direct::State::Ready || s.state == direct::State::Playing || s.state == direct::State::Paused;
  if (settled && s.position != direct::kNone && to >= s.position && to - s.position < 500000) {
    std::printf("[direct] MediaSource: %.3f s is played through to, from %.3f s\n", seconds, s.position / 1e6);
    return;
  }
  p->player->seek(to);
}
void setSpeed(rnw_msp* p, double rate) { p->player->setSpeed(rate); }
void setArea(rnw_msp* p, int x, int y, int w, int h) { p->player->setArea(x, y, w, h); }

void status(rnw_msp* p, rnw_msp_status* out) {
  const Player::Status s = p->player->status();
  static const int kStates[] = {RNW_MSP_OPENING, RNW_MSP_READY,  RNW_MSP_PLAYING, RNW_MSP_PAUSED,
                                RNW_MSP_SEEKING, RNW_MSP_ENDED, RNW_MSP_ERROR};
  *out = {};
  out->state = kStates[int(s.state)];
  out->buffering = s.buffering ? 1 : 0;
  out->position = s.position == direct::kNone ? 0 : s.position / 1e6;
  p->source->picture(out->width, out->height);
  std::snprintf(out->error, sizeof out->error, "%s", s.error.c_str());
}

const char* unavailable() {
  static const std::string why = direct::Decoder::unavailable();
  return why.c_str();
}

const rnw_msp_api kApi = {RNW_MSP_ABI, unavailable, supported, create, destroy, addBuffer, append, remove, setDuration,
                          endOfStream, play, pause, seek, setSpeed, setArea, status};

} // namespace

extern "C" __attribute__((visibility("default"))) const rnw_msp_api* rnw_media_source_player(void) { return &kApi; }
