#include "StreamUrls.h"

#include <cctype>
#include <cstring>
#include <vector>

namespace rnwebos::StreamUrls {
namespace {

bool hasScheme(const std::string& s) {
  size_t i = 0;
  while (i < s.size() && (std::isalnum((unsigned char)s[i]) || std::strchr("+-.", s[i]))) ++i;
  return i > 0 && i < s.size() && s[i] == ':' && std::isalpha((unsigned char)s[0]);
}

bool startsWith(const std::string& s, const char* p) { return s.compare(0, std::strlen(p), p) == 0; }

std::string lower(std::string s) {
  for (auto& c : s) c = char(std::tolower((unsigned char)c));
  return s;
}

// "a/./b/../c" -> "a/c" (path starts with '/')
std::string normalized(const std::string& path) {
  std::vector<std::string> parts;
  size_t at = 1;
  for (;;) {
    size_t end = path.find('/', at);
    std::string part = path.substr(at, end == std::string::npos ? std::string::npos : end - at);
    bool last = end == std::string::npos;
    if (part == "..") {
      if (!parts.empty()) parts.pop_back();
      if (last) parts.push_back("");
    } else if (part == ".") {
      if (last) parts.push_back("");
    } else parts.push_back(part);
    if (last) break;
    at = end + 1;
  }
  std::string out;
  for (auto& p : parts) out += "/" + p;
  return out;
}

std::string trimmed(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

std::string xmlEscaped(const std::string& s) {
  std::string out;
  for (char c : s) out += c == '&' ? "&amp;" : c == '<' ? "&lt;" : std::string(1, c);
  return out;
}

} // namespace

std::string resolve(const std::string& base, const std::string& ref) {
  if (ref.empty() || hasScheme(ref)) return ref.empty() ? base : ref;
  size_t host = base.find("://");
  if (host == std::string::npos) return ref;
  if (startsWith(ref, "//")) return base.substr(0, host + 1) + ref;
  size_t pathAt = base.find_first_of("/?#", host + 3);
  std::string origin = base.substr(0, pathAt);
  std::string path = pathAt == std::string::npos ? "/" : base.substr(pathAt);
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty()) path = "/";
  size_t q = ref.find_first_of("?#");
  std::string refPath = ref.substr(0, q), rest = q == std::string::npos ? "" : ref.substr(q);
  if (refPath.empty()) return origin + path + rest;
  if (refPath[0] != '/') refPath = path.substr(0, path.rfind('/') + 1) + refPath;
  return origin + normalized(refPath) + rest;
}

std::string proxied(const std::string& prefix, const std::string& url) {
  std::string head = lower(url.substr(0, 8));
  if (startsWith(head, "https://")) return prefix + "https/" + url.substr(8);
  if (startsWith(head, "http://")) return prefix + "http/" + url.substr(7);
  return url;
}

std::string unproxied(const std::string& path) {
  if (startsWith(path, "https/") && path.size() > 6) return "https://" + path.substr(6);
  if (startsWith(path, "http/") && path.size() > 5) return "http://" + path.substr(5);
  return "";
}

bool isHls(const std::string& text) {
  return startsWith(text, "#EXTM3U") || startsWith(text, "\xEF\xBB\xBF#EXTM3U");
}

bool isDash(const std::string& text) {
  size_t a = startsWith(text, "\xEF\xBB\xBF") ? 3 : 0;
  a = text.find_first_not_of(" \t\r\n", a);
  if (a == std::string::npos || text[a] != '<') return false;
  size_t mpd = text.find("<MPD");
  return mpd != std::string::npos && mpd - a < 4096;
}

std::string rewriteHls(const std::string& text, const std::string& base, const std::string& prefix) {
  auto url = [&](const std::string& ref) { return proxied(prefix, resolve(base, ref)); };
  std::string out;
  for (size_t at = 0; at < text.size();) {
    size_t end = text.find('\n', at);
    std::string line = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
    at = end == std::string::npos ? text.size() : end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::string t = trimmed(line);
    if (at > 0 && startsWith(line, "\xEF\xBB\xBF")) t = line; // the BOM before #EXTM3U
    else if (!t.empty() && t[0] != '#') line = url(t);
    if (startsWith(line, "#EXT")) { // URI="..." of keys, maps, renditions, parts
      for (size_t i = 0; (i = line.find("URI=\"", i)) != std::string::npos;) {
        size_t v = i + 5, e = line.find('"', v);
        if (e == std::string::npos) break;
        if (i > 0 && (line[i - 1] == ':' || line[i - 1] == ',' || line[i - 1] == ' ')) {
          std::string to = url(line.substr(v, e - v));
          line.replace(v, e - v, to);
          i = v + to.size();
        } else i = e;
      }
    }
    out += line + "\n";
  }
  return out;
}

// Relative URLs follow the MPD's BaseURL, which is made the proxied one; absolute ones are proxied
// one by one.
std::string rewriteDash(const std::string& text, const std::string& base, const std::string& prefix) {
  const std::string from = xmlEscaped(base);
  auto leaves = [](const std::string& ref) { return hasScheme(ref) || startsWith(ref, "/"); };
  auto url = [&](const std::string& ref) { return proxied(prefix, resolve(from, ref)); };
  size_t mpd = text.find("<MPD");
  size_t period = text.find("<Period", mpd);
  if (mpd == std::string::npos || period == std::string::npos) return text;
  bool hasBase = false;
  size_t afterInfo = std::string::npos; // where an MPD's BaseURL goes
  std::string out = text.substr(0, mpd);
  for (size_t at = mpd; at < text.size();) {
    size_t open = text.find('<', at);
    if (open == std::string::npos) { out += text.substr(at); break; }
    out += text.substr(at, open - at);
    if (text.compare(open, 4, "<!--") == 0) {
      size_t e = text.find("-->", open);
      at = e == std::string::npos ? text.size() : e + 3;
      continue;
    }
    size_t close = open; // the tag's '>', outside its quotes
    char quote = 0;
    while (++close < text.size()) {
      char c = text[close];
      if (quote) { if (c == quote) quote = 0; }
      else if (c == '"' || c == '\'') quote = c;
      else if (c == '>') break;
    }
    if (close >= text.size()) { out += text.substr(open); break; }
    std::string tag = text.substr(open, close + 1 - open);
    at = close + 1;
    for (const char* name : {"media", "initialization", "index", "sourceURL"}) {
      for (size_t i = 0; (i = tag.find(name, i)) != std::string::npos;) {
        size_t v = i + std::strlen(name);
        bool whole = i > 0 && std::isspace((unsigned char)tag[i - 1]);
        while (v < tag.size() && std::isspace((unsigned char)tag[v])) ++v;
        if (!whole || v >= tag.size() || tag[v] != '=') { i = i + 1; continue; }
        ++v;
        while (v < tag.size() && std::isspace((unsigned char)tag[v])) ++v;
        size_t e = v < tag.size() && (tag[v] == '"' || tag[v] == '\'') ? tag.find(tag[v], v + 1) : std::string::npos;
        if (e == std::string::npos) break;
        std::string value = tag.substr(v + 1, e - v - 1);
        std::string to = leaves(value) ? url(value) : value;
        tag.replace(v + 1, e - v - 1, to);
        i = v + 2 + to.size();
      }
    }
    out += tag;
    bool isBase = startsWith(tag, "<BaseURL"), isLocation = startsWith(tag, "<Location");
    if ((startsWith(tag, "<MPD") || startsWith(tag, "</ProgramInformation")) && open < period) afterInfo = out.size();
    if ((isBase || isLocation) && tag[tag.size() - 2] != '/') {
      size_t e = text.find('<', at);
      if (e == std::string::npos) continue;
      std::string ref = trimmed(text.substr(at, e - at));
      bool top = open < period;
      if (isBase && top) hasBase = true;
      out += top || leaves(ref) ? url(ref) : ref;
      at = e;
    }
  }
  if (!hasBase && afterInfo != std::string::npos) {
    std::string dir = from.substr(0, from.find_first_of("?#"));
    out.insert(afterInfo, "<BaseURL>" + url(resolve(dir, ".")) + "</BaseURL>");
  }
  return out;
}

} // namespace rnwebos::StreamUrls
