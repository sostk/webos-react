#include "DotLottie.h"

#include <dlfcn.h>
#include <folly/json.h>
#include <zlib.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>

namespace rnwebos {
namespace {

uint16_t u16(const std::string& b, size_t at) { return uint8_t(b[at]) | uint16_t(uint8_t(b[at + 1])) << 8; }
uint32_t u32(const std::string& b, size_t at) { return u16(b, at) | uint32_t(u16(b, at + 2)) << 16; }

struct Entry { uint16_t method; uint32_t compressed, size, local; };

// the zip's central directory: name -> entry ("" and *error when it isn't a zip)
std::map<std::string, Entry> listZip(const std::string& z, std::string* error) {
  std::map<std::string, Entry> out;
  if (z.size() < 22) { *error = "not a .lottie file (too short)"; return out; }
  size_t end = std::string::npos;
  for (size_t i = z.size() - 22 + 1; i-- > 0 && z.size() - i <= 22 + 65535;)
    if (u32(z, i) == 0x06054b50) { end = i; break; }
  if (end == std::string::npos) { *error = "not a .lottie file (no zip directory)"; return out; }
  size_t count = u16(z, end + 10), at = u32(z, end + 16);
  for (size_t n = 0; n < count; n++) {
    if (at + 46 > z.size() || u32(z, at) != 0x02014b50) { *error = "a damaged .lottie file"; out.clear(); return out; }
    size_t nameLen = u16(z, at + 28), extra = u16(z, at + 30), comment = u16(z, at + 32);
    if (at + 46 + nameLen > z.size()) { *error = "a damaged .lottie file"; out.clear(); return out; }
    out[z.substr(at + 46, nameLen)] = {u16(z, at + 10), u32(z, at + 20), u32(z, at + 24), u32(z, at + 42)};
    at += 46 + nameLen + extra + comment;
  }
  return out;
}

// zlib, from the TV (raw deflate, as zip stores it)
struct Zlib {
  int (*init)(z_streamp, int, const char*, int) = nullptr;
  int (*inflate)(z_streamp, int) = nullptr;
  int (*end)(z_streamp) = nullptr;
};
const Zlib* zlib() {
  static Zlib z = [] {
    Zlib r;
    void* h = dlopen("libz.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!h) h = dlopen("libz.so", RTLD_NOW | RTLD_GLOBAL);
    if (!h) return r;
    r.init = reinterpret_cast<decltype(r.init)>(dlsym(h, "inflateInit2_"));
    r.inflate = reinterpret_cast<decltype(r.inflate)>(dlsym(h, "inflate"));
    r.end = reinterpret_cast<decltype(r.end)>(dlsym(h, "inflateEnd"));
    return r;
  }();
  return z.init && z.inflate && z.end ? &z : nullptr;
}

bool readEntry(const std::string& z, const Entry& e, std::string* out, std::string* error) {
  if (size_t(e.local) + 30 > z.size() || u32(z, e.local) != 0x04034b50) { *error = "a damaged .lottie file"; return false; }
  size_t data = e.local + 30 + u16(z, e.local + 26) + u16(z, e.local + 28);
  if (data + e.compressed > z.size()) { *error = "a damaged .lottie file"; return false; }
  if (e.method == 0) { *out = z.substr(data, e.compressed); return true; }
  if (e.method != 8) { *error = "a .lottie file packed in an unknown way (zip method " + std::to_string(e.method) + ")"; return false; }
  const Zlib* lib = zlib();
  if (!lib) { *error = "no zlib on this TV to unpack the .lottie file"; return false; }
  out->assign(e.size, '\0');
  z_stream s{};
  s.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(z.data() + data));
  s.avail_in = e.compressed;
  s.next_out = reinterpret_cast<Bytef*>(out->data());
  s.avail_out = e.size;
  if (lib->init(&s, -MAX_WBITS, ZLIB_VERSION, int(sizeof(z_stream))) != Z_OK) { *error = "zlib failed"; return false; }
  int r = lib->inflate(&s, Z_FINISH);
  lib->end(&s);
  if (r != Z_STREAM_END || s.total_out != e.size) { *error = "a damaged .lottie file (inflate)"; return false; }
  return true;
}

std::string base64(const std::string& in) {
  static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((in.size() + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < in.size(); i += 3) {
    uint32_t v = uint8_t(in[i]) << 16 | uint8_t(in[i + 1]) << 8 | uint8_t(in[i + 2]);
    out += {k[v >> 18], k[v >> 12 & 63], k[v >> 6 & 63], k[v & 63]};
  }
  if (i + 1 == in.size()) {
    uint32_t v = uint8_t(in[i]) << 16;
    out += {k[v >> 18], k[v >> 12 & 63], '=', '='};
  } else if (i + 2 == in.size()) {
    uint32_t v = uint8_t(in[i]) << 16 | uint8_t(in[i + 1]) << 8;
    out += {k[v >> 18], k[v >> 12 & 63], k[v >> 6 & 63], '='};
  }
  return out;
}

std::string mimeOf(const std::string& b, const std::string& name) {
  if (b.size() >= 8 && b.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0) return "image/png";
  if (b.size() >= 3 && uint8_t(b[0]) == 0xff && uint8_t(b[1]) == 0xd8) return "image/jpeg";
  if (b.size() >= 12 && b.compare(0, 4, "RIFF") == 0 && b.compare(8, 4, "WEBP") == 0) return "image/webp";
  if (b.size() >= 4 && b.compare(0, 4, "GIF8") == 0) return "image/gif";
  if (name.size() > 4 && name.compare(name.size() - 4, 4, ".svg") == 0) return "image/svg+xml";
  return "image/png";
}

bool endsWith(const std::string& a, const std::string& b) { return a.size() >= b.size() && a.compare(a.size() - b.size(), b.size(), b) == 0; }

} // namespace

std::string dotLottieToJson(const std::string& zip, const std::string& animationId, std::string* error) {
  auto entries = listZip(zip, error);
  if (entries.empty()) { if (error->empty()) *error = "an empty .lottie file"; return ""; }
  auto read = [&](const std::string& name, std::string* out) {
    auto it = entries.find(name);
    return it != entries.end() && readEntry(zip, it->second, out, error);
  };
  // the animation: the id asked for, else the manifest's first, else the first animation in the zip
  std::string id = animationId, json;
  if (id.empty()) {
    std::string manifest;
    if (read("manifest.json", &manifest)) {
      try {
        auto m = folly::parseJson(manifest);
        auto* list = m.get_ptr("animations");
        if (list && list->isArray() && !list->empty() && (*list)[0].get_ptr("id")) id = (*list)[0]["id"].asString();
      } catch (...) {}
    }
    error->clear();
  }
  bool found = !id.empty() && (read("animations/" + id + ".json", &json) || read("a/" + id + ".json", &json));
  if (!found && error->empty() && animationId.empty())
    for (auto& [name, e] : entries)
      if ((name.rfind("animations/", 0) == 0 || name.rfind("a/", 0) == 0) && endsWith(name, ".json")) {
        found = readEntry(zip, e, &json, error);
        break;
      }
  if (!found) {
    if (error->empty()) *error = animationId.empty() ? "no animation in the .lottie file" : "no animation \"" + animationId + "\" in the .lottie file";
    return "";
  }
  // its images, put inline (ThorVG reads data: URIs; a path would be looked for on disk)
  return inlineLottieImages(json, [&](const std::string& dir, const std::string& file, std::string* bytes) {
    bool ok = read(dir + file, bytes) || read("images/" + file, bytes) || read("i/" + file, bytes);
    if (!ok)
      for (auto& [name, e] : entries)
        if (endsWith(name, "/" + file) && readEntry(zip, e, bytes, error)) { ok = true; break; }
    error->clear();
    return ok;
  }, error, true);
}

std::string inlineLottieImages(const std::string& json, const ImageReader& read, std::string* error, bool always) {
  // a quick look first, so animations without image files aren't parsed twice: a non-empty "u"
  bool files = always;
  for (size_t at = json.find("\"u\""); at != std::string::npos && !files; at = json.find("\"u\"", at + 3)) {
    size_t k = at + 3;
    while (k < json.size() && (json[k] == ' ' || json[k] == ':' || json[k] == '\n' || json[k] == '\t')) k++;
    files = k + 1 < json.size() && json[k] == '"' && json[k + 1] != '"';
  }
  if (!files) return json;
  folly::dynamic anim;
  try { anim = folly::parseJson(json); } catch (...) { *error = "the animation is not JSON"; return ""; }
  auto* assets = anim.get_ptr("assets");
  bool changed = false;
  if (assets && assets->isArray())
    for (auto& a : *assets) {
      auto* p = a.get_ptr("p");
      if (!p || !p->isString() || a.get_ptr("layers")) continue;
      if (auto* e = a.get_ptr("e"); e && e->isInt() && e->asInt() == 1) continue; // embedded already
      std::string file = p->asString(), dir = a.get_ptr("u") && a["u"].isString() ? a["u"].asString() : "";
      if (file.rfind("data:", 0) == 0) continue;
      while (!dir.empty() && dir[0] == '/') dir.erase(0, 1);
      if (!dir.empty() && dir.back() != '/') dir += '/';
      std::string bytes;
      if (!read(dir, file, &bytes)) {
        std::printf("[lottie] image not found: %s%s\n", dir.c_str(), file.c_str());
        continue; // drawn without it, as a missing image is elsewhere
      }
      a["p"] = "data:" + mimeOf(bytes, file) + ";base64," + base64(bytes);
      a["u"] = "";
      a["e"] = 1;
      changed = true;
    }
  return changed ? folly::toJson(anim) : json;
}

} // namespace rnwebos
