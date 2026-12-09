// SPDX-License-Identifier: MIT
//
// HLS playlists and DASH manifests, read into the same lists of segments. Times are microseconds.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "Media.h"

namespace direct {

struct Part { // a file, or some of its bytes
  std::string url;
  int64_t from = 0, size = -1;
  bool operator==(const Part& o) const { return url == o.url && from == o.from && size == o.size; }
};

struct Segment {
  Part data, init;                // init: what must come before it, if it has a url
  int64_t start = 0, duration = 0; // in the stream
  int64_t number = 0;
  int stretch = 0;                // HLS discontinuities and DASH periods: times start anew
  int64_t offset = kNone;         // stream time less the media's own, when the manifest says
  std::string key, iv;            // AES-128: the key's url, the 16 bytes
};

struct Rendition {
  std::string playlist; // HLS
  std::string codecs, audioGroup, textGroup;
  int64_t bandwidth = 0;
  int width = 0, height = 0;
  double rate = 0;
  Part index; // DASH: where its segment index is
  int64_t indexOffset = 0, indexStart = 0;
  bool loaded = false, live = false;
  std::vector<Segment> segments;
};

struct Group { // a choice of sound or subtitles
  std::string id, language, title, mime;
  bool isDefault = false;
  int channels = 0;
  std::vector<Rendition> renditions; // none: the sound is with the picture
};

struct Manifest {
  bool dash = false, live = false, isProtected = false;
  int64_t duration = kNone;
  int64_t refresh = 2000000; // live: look again after
  std::vector<Rendition> video;
  std::vector<Group> audio, text;
};

std::string resolveUrl(const std::string& base, const std::string& url);
bool isHls(const std::string& text);
// A master playlist, or a media playlist (then one Rendition, loaded)
bool parseHls(const std::string& text, const std::string& url, Manifest&, std::string& error);
// The segments of one; a live one's times go on from those it had
bool parseHlsMedia(const std::string& text, const std::string& url, Rendition&, int64_t& target, std::string& error);
bool parseDash(const std::string& text, const std::string& url, int64_t now, Manifest&, std::string& error); // now: Unix time
bool parseDashIndex(const std::vector<uint8_t>& bytes, Rendition&); // "sidx"

struct Caption {
  int64_t from, to;
  std::string text;
};
// WebVTT. map: the media time its zero stands for (X-TIMESTAMP-MAP), or kNone
std::vector<Caption> parseVtt(const std::string& text, int64_t& map);

} // namespace direct
