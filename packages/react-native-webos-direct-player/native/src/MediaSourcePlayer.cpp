// SPDX-License-Identifier: MIT
//
// rnw_media_source_player() (react-native-webos/MediaSourcePlayer.h): a web page's MediaSource played
// by a Player on an MseSource, for react-native-webos's <WebView>.
#include <react-native-webos/MediaSourcePlayer.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#include "Mse.h"
#include "Player.h"

using direct::MseSource;
using direct::Player;

struct rnw_msp {
  MseSource* source = nullptr; // the player's
  std::unique_ptr<Player> player;
};

namespace {

// "video/mp4; codecs=\"avc1.640028, mp4a.40.2\"": a container the demuxer reads, and codecs the TV
// decodes (or, for sound, that are converted for it)
int supported(const char* mime) {
  if (!mime) return 0;
  std::string m(mime);
  for (char& c : m) c = char(std::tolower(static_cast<unsigned char>(c)));
  const std::string type = m.substr(0, m.find(';'));
  const bool mp4 = type == "video/mp4" || type == "audio/mp4";
  const bool webm = type == "video/webm" || type == "audio/webm";
  if (!mp4 && !webm) return 0;
  const size_t at = m.find("codecs=");
  if (at == std::string::npos) return 1;
  std::string list = m.substr(at + 7);
  list.erase(std::remove(list.begin(), list.end(), '"'), list.end());
  size_t from = 0;
  while (from < list.size()) {
    size_t end = list.find(',', from);
    if (end == std::string::npos) end = list.size();
    std::string c = list.substr(from, end - from);
    c.erase(0, c.find_first_not_of(' '));
    c = c.substr(0, c.find_first_of(" ;"));
    from = end + 1;
    auto is = [&](const char* p) { return c.rfind(p, 0) == 0; };
    if (is("avc1") || is("avc3")) { if (!direct::Decoder::decodes("H264")) return 0; }
    else if (is("hvc1") || is("hev1")) { if (!direct::Decoder::decodes("H265")) return 0; }
    else if (is("vp09") || c == "vp9" || is("vp9.")) { if (!direct::Decoder::decodes("VP9")) return 0; }
    else if (is("av01")) { if (!direct::Decoder::decodes("AV1")) return 0; }
    else if (is("mp4a") || c == "opus" || c == "vorbis" || is("ac-3") || is("ec-3") || c == "flac") {}
    else return 0;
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
void seek(rnw_msp* p, double seconds) { p->player->seek(int64_t(seconds * 1e6)); }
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
