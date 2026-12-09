// SPDX-License-Identifier: MIT
#include "Manifest.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <sstream>

namespace direct {
namespace {

constexpr double kMicro = 1e6;
bool starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }

// ---- HLS

using Attributes = std::map<std::string, std::string>;
Attributes attributes(const std::string& s) { // NAME=value,NAME="value, with commas"
  Attributes out;
  for (size_t at = 0; at < s.size();) {
    const size_t eq = s.find('=', at);
    if (eq == std::string::npos) break;
    std::string name = s.substr(at, eq - at), value;
    name.erase(0, name.find_first_not_of(" ,"));
    at = eq + 1;
    if (at < s.size() && s[at] == '"') {
      const size_t close = std::min(s.find('"', at + 1), s.size());
      value = s.substr(at + 1, close - at - 1);
      at = std::min(s.find(',', close), s.size() - 1) + 1;
    } else {
      const size_t comma = std::min(s.find(',', at), s.size());
      value = s.substr(at, comma - at);
      at = comma + 1;
    }
    out[name] = value;
  }
  return out;
}

std::vector<std::string> lines(const std::string& text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);) {
    while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
    out.push_back(l);
  }
  return out;
}

void byteRange(const std::string& s, Part& p, int64_t follows) { // size[@from]
  p.size = std::atoll(s.c_str());
  const size_t at = s.find('@');
  p.from = at == std::string::npos ? follows : std::atoll(s.c_str() + at + 1);
}

// ---- XML, as much of it as manifests use

struct Xml {
  std::string name, text;
  std::map<std::string, std::string> attributes;
  std::vector<std::unique_ptr<Xml>> children;
  const std::string* attribute(const char* n) const {
    auto it = attributes.find(n);
    return it == attributes.end() ? nullptr : &it->second;
  }
  std::string get(const char* n, const char* otherwise = "") const {
    auto* a = attribute(n);
    return a ? *a : otherwise;
  }
  const Xml* child(const char* n) const {
    for (auto& c : children)
      if (c->name == n) return c.get();
    return nullptr;
  }
  std::vector<const Xml*> all(const char* n) const {
    std::vector<const Xml*> out;
    for (auto& c : children)
      if (c->name == n) out.push_back(c.get());
    return out;
  }
};

std::string unescape(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    static const std::pair<const char*, char> known[] = {{"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''}};
    bool found = false;
    for (auto& [code, c] : known)
      if (s.compare(i, std::strlen(code), code) == 0) {
        out += c;
        i += std::strlen(code) - 1;
        found = true;
        break;
      }
    if (!found) out += s[i];
  }
  return out;
}

std::unique_ptr<Xml> parseXml(const std::string& s) {
  auto root = std::make_unique<Xml>();
  std::vector<Xml*> open{root.get()};
  for (size_t at = 0; at < s.size();) {
    if (s[at] != '<') {
      const size_t end = std::min(s.find('<', at), s.size());
      open.back()->text += unescape(s.substr(at, end - at));
      at = end;
      continue;
    }
    if (s.compare(at, 4, "<!--") == 0) {
      at = s.find("-->", at);
      if (at == std::string::npos) break;
      at += 3;
      continue;
    }
    // the tag's end, not one inside quotes
    size_t end = at + 1;
    for (char quote = 0; end < s.size() && (quote || s[end] != '>'); ++end)
      if (quote ? s[end] == quote : (s[end] == '"' || s[end] == '\'')) quote = quote ? 0 : s[end];
    if (end >= s.size()) break;
    std::string tag = s.substr(at + 1, end - at - 1);
    at = end + 1;
    if (tag.empty() || tag[0] == '?' || tag[0] == '!') continue;
    if (tag[0] == '/') {
      if (open.size() > 1) open.pop_back();
      continue;
    }
    const bool closed = tag.back() == '/';
    if (closed) tag.pop_back();
    auto x = std::make_unique<Xml>();
    size_t i = std::min(tag.find_first_of(" \t\r\n"), tag.size());
    x->name = tag.substr(0, i);
    x->name.erase(0, x->name.find(':') + 1); // (none: npos + 1 is 0)
    while (i < tag.size()) {
      i = tag.find_first_not_of(" \t\r\n", i);
      const size_t eq = i == std::string::npos ? i : tag.find('=', i);
      if (eq == std::string::npos) break;
      std::string n = tag.substr(i, eq - i);
      n.erase(n.find_last_not_of(" \t\r\n") + 1);
      const size_t q = tag.find_first_of("\"'", eq);
      const size_t close = q == std::string::npos ? q : tag.find(tag[q], q + 1);
      if (close == std::string::npos) break;
      x->attributes[n] = unescape(tag.substr(q + 1, close - q - 1));
      i = close + 1;
    }
    Xml* made = x.get();
    open.back()->children.push_back(std::move(x));
    if (!closed) open.push_back(made);
    if (open.size() > 64) return nullptr;
  }
  return root;
}

// ---- DASH

int64_t isoDuration(const std::string& s) { // PT1H2M3.4S
  double total = 0;
  bool time = false;
  const char* p = s.c_str();
  if (*p++ != 'P') return kNone;
  while (*p) {
    if (*p == 'T') {
      time = true;
      ++p;
      continue;
    }
    char* end;
    const double n = std::strtod(p, &end);
    if (end == p || !*end) break;
    total += n * (*end == 'D' ? 86400 : *end == 'H' ? 3600 : *end == 'M' ? (time ? 60 : 2592000) : *end == 'S' ? 1 : *end == 'Y' ? 31536000 : 0);
    p = end + 1;
  }
  return std::llround(total * kMicro);
}

int64_t isoTime(const std::string& s) { // 2026-01-02T03:04:05.6Z
  std::tm t{};
  double seconds = 0;
  if (std::sscanf(s.c_str(), "%d-%d-%dT%d:%d:%lf", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &seconds) < 6) return 0;
  t.tm_year -= 1900;
  t.tm_mon -= 1;
  int64_t at = int64_t(timegm(&t)) * 1000000 + std::llround(seconds * kMicro);
  const size_t zone = s.find_first_of("+-", 19);
  int h = 0, m = 0;
  if (zone != std::string::npos && std::sscanf(s.c_str() + zone + 1, "%d:%d", &h, &m) >= 1) at -= (s[zone] == '+' ? 1 : -1) * (h * 3600LL + m * 60) * 1000000;
  return at;
}

Part partRange(const std::string& url, const std::string& range) { // first-last
  Part p{url};
  long long a, b;
  if (std::sscanf(range.c_str(), "%lld-%lld", &a, &b) == 2) {
    p.from = a;
    p.size = b - a + 1;
  }
  return p;
}

std::string fill(const std::string& form, const std::string& id, int64_t bandwidth, int64_t number, int64_t time) { // $Number%05d$
  std::string out;
  for (size_t at = 0; at < form.size();) {
    if (form[at] != '$') {
      out += form[at++];
      continue;
    }
    const size_t end = form.find('$', at + 1);
    if (end == std::string::npos) return out + form.substr(at);
    std::string name = form.substr(at + 1, end - at - 1);
    at = end + 1;
    int width = 0;
    if (size_t f = name.find('%'); f != std::string::npos) {
      width = std::min(20, std::atoi(name.c_str() + f + 1 + (name[f + 1] == '0')));
      name.erase(f);
    }
    char text[32];
    auto add = [&](int64_t v) {
      std::snprintf(text, sizeof text, "%0*lld", width, static_cast<long long>(v));
      out += text;
    };
    if (name.empty()) out += '$';
    else if (name == "RepresentationID") out += id;
    else if (name == "Bandwidth") add(bandwidth);
    else if (name == "Number") add(number);
    else if (name == "Time") add(time);
  }
  return out;
}

// An attribute, or child, of the nearest of these elements that has it
struct Chain {
  std::vector<const Xml*> elements; // nearest first
  const std::string* attribute(const char* n) const {
    for (auto* e : elements)
      if (e)
        if (auto* a = e->attribute(n)) return a;
    return nullptr;
  }
  int64_t number(const char* n, int64_t otherwise) const {
    auto* a = attribute(n);
    return a ? std::atoll(a->c_str()) : otherwise;
  }
  const Xml* child(const char* n) const {
    for (auto* e : elements)
      if (e)
        if (auto* c = e->child(n)) return c;
    return nullptr;
  }
};

struct Period {
  int64_t start, end; // (kNone: not known)
  int index;
  bool live;
  int64_t now, window; // live: the time now and how far back there is, from the stream's zero
};

void dashSegments(const Xml& period, const Xml& set, const Xml& rep, const std::string& base, const Period& in, Rendition& r) {
  auto chain = [&](const char* n) { return Chain{{rep.child(n), set.child(n), period.child(n)}}; };
  const std::string id = rep.get("id");
  auto add = [&](Segment s) {
    s.stretch = in.index;
    r.segments.push_back(std::move(s));
  };
  Chain t = chain("SegmentTemplate"), list = chain("SegmentList");
  const bool isTemplate = t.elements[0] || t.elements[1] || t.elements[2];
  if (!isTemplate && !(list.elements[0] || list.elements[1] || list.elements[2])) {
    // one file, with an index of its segments
    Chain b = chain("SegmentBase");
    const int64_t scale = std::max<int64_t>(1, b.number("timescale", 1));
    auto* range = b.attribute("indexRange");
    const Xml* init = b.child("Initialization");
    if (range) {
      r.index = partRange(base, *range);
      r.indexStart = in.start;
      r.indexOffset = in.start - b.number("presentationTimeOffset", 0) * 1000000 / scale;
      Segment s;
      s.init = init && init->attribute("range") ? partRange(base, init->get("range")) : Part{base, 0, r.index.from};
      s.stretch = in.index;
      r.segments = {s}; // replaced once the index is read
    } else { // the whole of it
      Segment s;
      s.data.url = base;
      s.start = in.start;
      s.duration = in.end == kNone ? 0 : in.end - in.start;
      s.offset = in.start;
      add(s);
      r.loaded = true;
    }
    return;
  }
  Chain& c = isTemplate ? t : list;
  const int64_t scale = std::max<int64_t>(1, c.number("timescale", 1)), first = c.number("startNumber", 1), shift = c.number("presentationTimeOffset", 0);
  const int64_t length = c.number("duration", 0);
  auto time = [&](int64_t v) { return int64_t(double(v) / double(scale) * kMicro); };
  Segment s;
  s.offset = in.start - time(shift);
  const Xml* init = c.child("Initialization");
  if (auto* form = c.attribute("initialization")) s.init.url = resolveUrl(base, fill(*form, id, r.bandwidth, 0, 0));
  else if (init) s.init = init->attribute("range") ? partRange(resolveUrl(base, init->get("sourceURL")), init->get("range")) : Part{resolveUrl(base, init->get("sourceURL"))};
  auto* media = c.attribute("media");
  std::vector<const Xml*> urls;
  for (auto* e : list.elements)
    if (e && urls.empty()) urls = e->all("SegmentURL");
  auto make = [&](int64_t number, int64_t at, int64_t d, size_t nth) {
    s.number = number;
    s.start = in.start + time(at - shift);
    s.duration = time(d);
    if (isTemplate) {
      s.data = {resolveUrl(base, fill(media ? *media : "", id, r.bandwidth, number, at))};
    } else {
      if (nth >= urls.size()) return false;
      const std::string url = urls[nth]->attribute("media") ? resolveUrl(base, urls[nth]->get("media")) : base;
      s.data = urls[nth]->attribute("mediaRange") ? partRange(url, urls[nth]->get("mediaRange")) : Part{url};
    }
    add(s);
    return r.segments.size() < 200000;
  };
  r.loaded = true;
  if (const Xml* line = c.child("SegmentTimeline")) {
    int64_t at = 0, number = first;
    size_t nth = 0;
    const auto all = line->all("S");
    for (size_t i = 0; i < all.size(); ++i) {
      if (auto* a = all[i]->attribute("t")) at = std::atoll(a->c_str());
      const int64_t d = std::atoll(all[i]->get("d").c_str());
      int64_t repeat = std::atoll(all[i]->get("r", "0").c_str());
      if (d <= 0) continue;
      if (repeat < 0) { // until the next one, or the end
        int64_t until = shift;
        if (i + 1 < all.size() && all[i + 1]->attribute("t")) until = std::atoll(all[i + 1]->get("t").c_str());
        else if (const int64_t e = in.end != kNone ? in.end : in.now; e != kNone) until = shift + int64_t(double(e - in.start) / kMicro * double(scale));
        repeat = std::max<int64_t>(0, (until - at + d - 1) / d - 1);
      }
      for (; repeat >= 0; --repeat, at += d)
        if (!make(number++, at, d, nth++)) return;
    }
  } else if (length > 0) {
    int64_t from = 0, count = int64_t(urls.size());
    if (isTemplate) {
      const int64_t end = in.live && (in.end == kNone || in.now < in.end) ? in.now : in.end;
      if (end == kNone) return;
      const double each = double(length) / double(scale) * kMicro;
      count = in.live ? int64_t(double(end - in.start) / each) : int64_t(std::ceil(double(end - in.start) / each - 0.01));
      if (in.live) from = std::max<int64_t>(0, int64_t(double(end - in.start - in.window) / each) + 1);
    }
    for (int64_t i = from; i < count; ++i)
      if (!make(first + i, shift + i * length, length, size_t(i))) return;
  }
}

double frameRate(const std::string& s) {
  const double n = std::atof(s.c_str());
  const size_t slash = s.find('/');
  const double d = slash == std::string::npos ? 1 : std::atof(s.c_str() + slash + 1);
  return d > 0 ? n / d : 0;
}

void appendSegments(Rendition& to, const Rendition& from) { // the next period
  to.segments.insert(to.segments.end(), from.segments.begin(), from.segments.end());
}

int64_t clockTime(const std::string& s) { // [h:]m:s.f
  double total = 0;
  const char* p = s.c_str();
  for (;;) {
    char* end;
    total = total * 60 + std::strtod(p, &end);
    if (end == p) return kNone;
    if (*end != ':') break;
    p = end + 1;
  }
  return std::llround(total * kMicro);
}

} // namespace

std::string resolveUrl(const std::string& base, const std::string& url) {
  if (url.empty()) return base;
  const size_t scheme = base.find("://");
  if (url.find("://") != std::string::npos || scheme == std::string::npos) return url;
  if (starts(url, "//")) return base.substr(0, scheme + 1) + url;
  const size_t path = std::min(base.find('/', scheme + 3), base.size());
  const std::string host = base.substr(0, path);
  std::string full;
  if (url[0] == '/') {
    full = url;
  } else {
    std::string dir = base.substr(path, base.find_first_of("?#", path) - path);
    if (url[0] == '?') return host + dir + url;
    dir.erase(dir.rfind('/') == std::string::npos ? 0 : dir.rfind('/'));
    full = dir + "/" + url;
  }
  const size_t query = std::min(full.find_first_of("?#"), full.size());
  std::vector<std::string> kept;
  std::istringstream in(full.substr(1, query - 1));
  for (std::string piece; std::getline(in, piece, '/');) {
    if (piece == "..") {
      if (!kept.empty()) kept.pop_back();
    } else if (piece != ".") {
      kept.push_back(piece);
    }
  }
  std::string out = host;
  for (auto& k : kept) out += "/" + k;
  if (query > 1 && full[query - 1] == '/') out += '/';
  return out + full.substr(query);
}

bool isHls(const std::string& text) { return text.find("#EXTM3U") < 16; }

bool parseHls(const std::string& text, const std::string& url, Manifest& m, std::string& error) {
  m = {};
  if (text.find("#EXT-X-STREAM-INF") == std::string::npos) {
    Rendition r;
    r.playlist = url;
    int64_t target = 0;
    if (!parseHlsMedia(text, url, r, target, error)) return false;
    m.live = r.live;
    m.refresh = std::max<int64_t>(1000000, target / 2);
    if (!r.live && !r.segments.empty()) m.duration = r.segments.back().start + r.segments.back().duration;
    m.video.push_back(std::move(r));
    return true;
  }
  const auto all = lines(text);
  for (size_t i = 0; i < all.size(); ++i) {
    if (starts(all[i], "#EXT-X-MEDIA:")) {
      Attributes a = attributes(all[i].substr(13));
      Group g;
      g.id = a["GROUP-ID"];
      g.language = a["LANGUAGE"];
      g.title = a["NAME"];
      g.isDefault = a["DEFAULT"] == "YES";
      g.channels = std::atoi(a["CHANNELS"].c_str());
      if (!a["URI"].empty()) {
        Rendition r;
        r.playlist = resolveUrl(url, a["URI"]);
        g.renditions.push_back(r);
      }
      if (a["TYPE"] == "AUDIO") m.audio.push_back(g);
      if (a["TYPE"] == "SUBTITLES" && !g.renditions.empty()) m.text.push_back(g);
    } else if (starts(all[i], "#EXT-X-STREAM-INF:")) {
      Attributes a = attributes(all[i].substr(18));
      size_t next = i + 1;
      while (next < all.size() && (all[next].empty() || all[next][0] == '#')) ++next;
      if (next >= all.size()) break;
      Rendition r;
      r.playlist = resolveUrl(url, all[next]);
      r.bandwidth = std::atoll((a.count("AVERAGE-BANDWIDTH") ? a["AVERAGE-BANDWIDTH"] : a["BANDWIDTH"]).c_str());
      r.codecs = a["CODECS"];
      r.audioGroup = a["AUDIO"];
      r.textGroup = a["SUBTITLES"];
      r.rate = std::atof(a["FRAME-RATE"].c_str());
      std::sscanf(a["RESOLUTION"].c_str(), "%dx%d", &r.width, &r.height);
      m.video.push_back(r);
    }
  }
  if (m.video.empty()) error = "the playlist is empty";
  return !m.video.empty();
}

bool parseHlsMedia(const std::string& text, const std::string& url, Rendition& r, int64_t& target, std::string& error) {
  if (!isHls(text)) {
    error = "not a playlist";
    return false;
  }
  std::vector<Segment> made;
  Segment s;
  int64_t number = 0, follows = 0;
  double at = 0;
  bool explicitIv = false, live = true, range = false;
  for (const std::string& l : lines(text)) {
    if (starts(l, "#EXT-X-TARGETDURATION:")) target = std::llround(std::atof(l.c_str() + 22) * kMicro);
    else if (starts(l, "#EXT-X-MEDIA-SEQUENCE:")) number = std::atoll(l.c_str() + 22);
    else if (starts(l, "#EXT-X-DISCONTINUITY-SEQUENCE:")) s.stretch = std::atoi(l.c_str() + 30);
    else if (l == "#EXT-X-DISCONTINUITY") ++s.stretch;
    else if (l == "#EXT-X-ENDLIST" || l == "#EXT-X-PLAYLIST-TYPE:VOD") live = false;
    else if (starts(l, "#EXTINF:")) s.duration = std::llround(std::atof(l.c_str() + 8) * kMicro);
    else if (starts(l, "#EXT-X-BYTERANGE:")) {
      byteRange(l.substr(17), s.data, follows);
      range = true;
    } else if (starts(l, "#EXT-X-MAP:")) {
      Attributes a = attributes(l.substr(11));
      s.init = {resolveUrl(url, a["URI"])};
      if (!a["BYTERANGE"].empty()) byteRange(a["BYTERANGE"], s.init, 0);
    } else if (starts(l, "#EXT-X-KEY:")) {
      Attributes a = attributes(l.substr(11));
      s.key.clear();
      explicitIv = false;
      if (a["METHOD"] == "AES-128") {
        s.key = resolveUrl(url, a["URI"]);
        const std::string& iv = a["IV"];
        if (iv.size() == 34) {
          explicitIv = true;
          s.iv.clear();
          for (int i = 0; i < 16; ++i) s.iv += char(std::strtol(iv.substr(size_t(2 + i * 2), 2).c_str(), nullptr, 16));
        }
      } else if (a["METHOD"] != "NONE") {
        error = "the stream is copy-protected (DRM)";
        return false;
      }
    } else if (!l.empty() && l[0] != '#') {
      s.data.url = resolveUrl(url, l);
      if (!range) s.data.from = 0, s.data.size = -1;
      s.number = number++;
      s.start = std::llround(at);
      at += double(s.duration);
      if (!s.key.empty() && !explicitIv) {
        s.iv.assign(16, 0);
        for (int i = 0; i < 8; ++i) s.iv[size_t(15 - i)] = char(s.number >> (8 * i));
      }
      made.push_back(s);
      follows = s.data.from + s.data.size;
      range = false;
    }
  }
  if (made.empty()) {
    error = "the playlist is empty";
    return false;
  }
  // a live playlist read again: times go on from what was known
  if (live && !r.segments.empty()) {
    const Segment &f = made.front(), &known = r.segments.front(), &last = r.segments.back();
    int64_t shift = last.start + last.duration - f.start; // (it jumped ahead)
    if (f.number >= known.number && f.number <= last.number) shift = r.segments[size_t(f.number - known.number)].start - f.start;
    for (Segment& x : made) x.start += shift;
  }
  r.segments = std::move(made);
  r.live = live;
  r.loaded = true;
  return true;
}

bool parseDash(const std::string& text, const std::string& url, int64_t now, Manifest& m, std::string& error) {
  auto root = parseXml(text);
  const Xml* mpd = root ? root->child("MPD") : nullptr;
  error = "not a stream this player knows";
  if (!mpd) return false;
  m = {};
  m.dash = true;
  m.live = mpd->get("type") == "dynamic";
  const int64_t total = isoDuration(mpd->get("mediaPresentationDuration"));
  if (!m.live) m.duration = total;
  if (int64_t r = isoDuration(mpd->get("minimumUpdatePeriod")); r > 0) m.refresh = std::max<int64_t>(r, 1000000);
  const int64_t zero = m.live ? isoTime(mpd->get("availabilityStartTime")) : 0;
  int64_t window = isoDuration(mpd->get("timeShiftBufferDepth"));
  if (window == kNone) window = 60LL * 1000000;
  auto baseOf = [](const Xml& x, const std::string& base) {
    const Xml* b = x.child("BaseURL");
    if (!b) return base;
    std::string t = b->text;
    t.erase(0, t.find_first_not_of(" \t\r\n"));
    t.erase(t.find_last_not_of(" \t\r\n") + 1);
    return resolveUrl(base, t);
  };
  const std::string top = baseOf(*mpd, url);
  const auto periods = mpd->all("Period");
  int64_t at = 0;
  for (size_t n = 0; n < periods.size(); ++n) {
    const Xml& p = *periods[n];
    if (int64_t s = isoDuration(p.get("start")); s != kNone) at = s;
    Period in{at, kNone, int(n), m.live, now - zero, std::min<int64_t>(window, 1800LL * 1000000)};
    if (int64_t d = isoDuration(p.get("duration")); d != kNone) in.end = at + d;
    else if (n + 1 < periods.size() && periods[n + 1]->attribute("start")) in.end = isoDuration(periods[n + 1]->get("start"));
    else if (total != kNone) in.end = total;
    const std::string periodBase = baseOf(p, top);
    for (const Xml* set : p.all("AdaptationSet")) {
      const std::string setBase = baseOf(*set, periodBase);
      Group g;
      g.language = set->get("lang");
      if (const Xml* label = set->child("Label")) g.title = label->text;
      for (const Xml* role : set->all("Role")) g.isDefault |= role->get("value") == "main";
      std::string type;
      bool trick = false;
      for (const Xml* e : set->all("EssentialProperty")) trick |= e->get("schemeIdUri").find("trickmode") != std::string::npos;
      for (const Xml* e : set->all("SupplementalProperty")) trick |= e->get("schemeIdUri").find("trickmode") != std::string::npos;
      if (trick) continue; // pictures for fast forward only
      for (const Xml* rep : set->all("Representation")) {
        Chain of{{rep, set}};
        auto text = [&](const char* name) {
          auto* a = of.attribute(name);
          return a ? *a : std::string();
        };
        Rendition r;
        r.bandwidth = std::atoll(rep->get("bandwidth").c_str());
        r.codecs = text("codecs");
        r.width = std::atoi(text("width").c_str());
        r.height = std::atoi(text("height").c_str());
        r.rate = frameRate(text("frameRate"));
        g.mime = text("mimeType");
        type = set->attribute("contentType") ? set->get("contentType") : g.mime.substr(0, g.mime.find('/'));
        if (type == "application") type = "text";
        if (type != "text" && (rep->child("ContentProtection") || set->child("ContentProtection"))) m.isProtected = true;
        if (const Xml* c = of.child("AudioChannelConfiguration")) g.channels = std::atoi(c->get("value").c_str());
        dashSegments(p, *set, *rep, baseOf(*rep, setBase), in, r);
        if (r.index.size > 0 && g.mime.find("webm") != std::string::npos) continue; // its index is another kind
        if (!r.segments.empty()) g.renditions.push_back(std::move(r));
      }
      if (g.renditions.empty()) continue;
      // the first period's choices, carried on with the most alike of the others'
      if (type == "video") {
        if (n == 0 || m.video.empty()) m.video.insert(m.video.end(), g.renditions.begin(), g.renditions.end());
        else for (Rendition& r : m.video) {
          if (!r.segments.empty() && r.segments.back().stretch == int(n)) continue;
          auto alike = std::min_element(g.renditions.begin(), g.renditions.end(), [&](auto& a, auto& b) { return std::llabs(a.bandwidth - r.bandwidth) < std::llabs(b.bandwidth - r.bandwidth); });
          if (alike->codecs.substr(0, 4) == r.codecs.substr(0, 4)) appendSegments(r, *alike);
        }
      } else if (type == "audio" || type == "text") {
        auto& all = type == "audio" ? m.audio : m.text;
        auto same = std::find_if(all.begin(), all.end(), [&](const Group& o) {
          return o.language == g.language && o.renditions[0].codecs == g.renditions[0].codecs && o.renditions[0].segments.back().stretch < int(n);
        });
        if (n == 0 || same == all.end()) {
          if (n == 0 || all.empty()) all.push_back(std::move(g));
        } else {
          for (size_t i = 0; i < same->renditions.size(); ++i) appendSegments(same->renditions[i], g.renditions[std::min(i, g.renditions.size() - 1)]);
        }
      }
    }
    if (in.end != kNone) at = in.end;
  }
  if (!m.live && m.duration == kNone && at > 0) m.duration = at;
  error = "there is no video in the stream";
  return !m.video.empty();
}

bool parseDashIndex(const std::vector<uint8_t>& b, Rendition& r) {
  auto u = [&](size_t at, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; ++i) v = v << 8 | (at + size_t(i) < b.size() ? b[at + size_t(i)] : 0);
    return v;
  };
  size_t box = 0;
  while (box + 32 <= b.size() && u(box + 4, 4) != 0x73696478) { // "sidx"
    const uint64_t n = u(box, 4);
    if (n < 8) return false;
    box += n;
  }
  if (box + 32 > b.size()) return false;
  const uint64_t size = u(box, 4);
  const int wide = b[box + 8] ? 8 : 4;
  const uint64_t scale = std::max<uint64_t>(1, u(box + 16, 4));
  size_t at = box + 20;
  uint64_t time = u(at, wide);
  int64_t from = r.index.from + int64_t(box + size) + int64_t(u(at + size_t(wide), wide));
  at += size_t(wide) * 2 + 2;
  Segment s = r.segments.empty() ? Segment{} : r.segments[0];
  s.offset = r.indexOffset;
  r.segments.clear();
  size_t count = size_t(u(at, 2));
  for (at += 2; count > 0 && at + 12 <= b.size(); --count, at += 12) {
    const uint64_t bytes = u(at, 4), d = u(at + 4, 4);
    if (bytes >> 31) return false; // an index of indexes
    s.data = {r.index.url, from, int64_t(bytes)};
    s.start = int64_t(double(time) / double(scale) * kMicro) + r.indexOffset;
    s.duration = int64_t(double(d) / double(scale) * kMicro);
    ++s.number;
    r.segments.push_back(s);
    from += int64_t(bytes);
    time += d;
  }
  r.loaded = true;
  return !r.segments.empty();
}

std::vector<Caption> parseVtt(const std::string& text, int64_t& map) {
  std::vector<Caption> out;
  map = kNone;
  const auto all = lines(text);
  for (size_t i = 0; i < all.size(); ++i) {
    if (starts(all[i], "X-TIMESTAMP-MAP=")) {
      const size_t ts = all[i].find("MPEGTS:"), local = all[i].find("LOCAL:");
      if (ts != std::string::npos && local != std::string::npos) map = std::atoll(all[i].c_str() + ts + 7) * 100 / 9 - clockTime(all[i].substr(local + 6));
    }
    const size_t arrow = all[i].find(" --> ");
    if (arrow == std::string::npos) continue;
    Caption c{clockTime(all[i].substr(0, arrow)), clockTime(all[i].substr(arrow + 5)), {}};
    for (++i; i < all.size() && !all[i].empty(); ++i) {
      if (!c.text.empty()) c.text += '\n';
      bool tag = false;
      for (char ch : all[i]) {
        if (ch == '<') tag = true;
        else if (ch == '>' && tag) tag = false;
        else if (!tag) c.text += ch;
      }
    }
    c.text = unescape(c.text);
    if (c.from != kNone && c.to != kNone) out.push_back(std::move(c));
  }
  return out;
}

} // namespace direct
