#include "VideoPlane.h"
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <algorithm>
#include <vector>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <set>

namespace rnwebos {
namespace {
struct Api {
  const char* (*create)(int) = nullptr;
  SDL_bool (*set)(const char*, SDL_Rect*, SDL_Rect*) = nullptr;
  // (id, whole source, part of it shown, destination). SetExportedWindow alone ignores its source
  // rect on the TV and keeps the picture's aspect inside the destination (seen on webOS 6.5).
  SDL_bool (*crop)(const char*, SDL_Rect*, SDL_Rect*, SDL_Rect*) = nullptr;
  void (*destroy)(const char*) = nullptr;
};
// The TV's own SDL functions, looked up in libSDL2 itself: this executable exports interposers
// with the same names (below), which RTLD_DEFAULT would find first.
void* sdlLibrary() {
  static void* h = dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_NOLOAD);
  return h;
}
const Api& api() {
  static Api a = [] {
    Api x;
    void* h = sdlLibrary();
    if (!h) return x;
    x.create = reinterpret_cast<decltype(x.create)>(dlsym(h, "SDL_webOSCreateExportedWindow"));
    x.set = reinterpret_cast<decltype(x.set)>(dlsym(h, "SDL_webOSSetExportedWindow"));
    x.destroy = reinterpret_cast<decltype(x.destroy)>(dlsym(h, "SDL_webOSDestroyExportedWindow"));
    x.crop = reinterpret_cast<decltype(x.crop)>(dlsym(h, "SDL_webOSExportedSetCropRegion"));
    std::printf("[video] exported video window %s%s\n", x.create && x.set && x.destroy ? "available" : "unavailable (fullscreen video)",
                x.crop ? ", crop region" : "");
    return x;
  }();
  return a;
}
std::mutex g_mutex;
std::set<std::string> g_ours;      // windows our renderer created and places
std::vector<std::string> g_pool;   // released windows, oldest first
std::string g_forMediaLibrary;     // handed to NDL when it asks SDL for a window
} // namespace

void VideoPlane::setWindowForMediaLibrary(const std::string& id) {
  std::lock_guard lock(g_mutex);
  g_forMediaLibrary = id;
}

bool VideoPlane::available() {
  const auto& a = api();
  return a.create && a.set && a.destroy;
}

std::string VideoPlane::createWindow() {
  if (!available()) return {};
  {
    std::lock_guard lock(g_mutex);
    if (!g_pool.empty()) { // the earliest window first: the one a player slot was initialised with
      std::string id = g_pool.front();
      g_pool.erase(g_pool.begin());
      std::printf("[video] window %s (reused)\n", id.c_str());
      return id;
    }
  }
  const char* id = api().create(0 /* video */);
  std::printf("[video] window %s\n", id ? id : "(null)");
  std::string s = id ? std::string(id) : std::string(); // copy: SDL owns the returned string
  if (!s.empty()) {
    std::lock_guard lock(g_mutex);
    g_ours.insert(s);
  }
  return s;
}

VideoPlane::Fit VideoPlane::fitFromString(const std::string& mode) {
  return mode == "cover" ? Fit::Cover : mode == "stretch" ? Fit::Stretch : Fit::Contain;
}

VideoPlane::Placement VideoPlane::fit(Fit mode, int srcW, int srcH, int x, int y, int w, int h) {
  Placement p{0, 0, double(srcW), double(srcH), x, y, w, h};
  if (srcW <= 0 || srcH <= 0 || w <= 0 || h <= 0 || mode == Fit::Stretch) return p;
  double s = mode == Fit::Cover ? std::max(double(w) / srcW, double(h) / srcH) : std::min(double(w) / srcW, double(h) / srcH);
  if (mode == Fit::Cover) { // the view filled: show the middle of the source
    p.sw = w / s;
    p.sh = h / s;
    p.sx = (srcW - p.sw) / 2;
    p.sy = (srcH - p.sh) / 2;
  } else {                  // the whole picture, centred in the view
    int dw = int(srcW * s + 0.5), dh = int(srcH * s + 0.5);
    p.x = x + (w - dw) / 2;
    p.y = y + (h - dh) / 2;
    p.w = dw;
    p.h = dh;
  }
  return p;
}

void VideoPlane::setWindow(const std::string& id, int srcW, int srcH, int x, int y, int w, int h, Fit mode, const int* clip) {
  if (id.empty() || !available() || srcW <= 0 || srcH <= 0 || w <= 0 || h <= 0) return;
  Placement p = fit(mode, srcW, srcH, x, y, w, h);
  // A view partly off screen (scrolled): clip the destination to the screen and show the matching
  // part of the picture (as webos-native-app-kit does). Fully off screen: leave it where it was.
  int cx0 = std::max(p.x, 0), cy0 = std::max(p.y, 0), cx1 = std::min(p.x + p.w, 1920), cy1 = std::min(p.y + p.h, 1080);
  if (clip) {
    cx0 = std::max(cx0, clip[0]);
    cy0 = std::max(cy0, clip[1]);
    cx1 = std::min(cx1, clip[2]);
    cy1 = std::min(cy1, clip[3]);
  }
  if (cx1 <= cx0 || cy1 <= cy0) return;
  double kx = p.sw / p.w, ky = p.sh / p.h;
  SDL_Rect src{int(p.sx + (cx0 - p.x) * kx + 0.5), int(p.sy + (cy0 - p.y) * ky + 0.5),
               int((cx1 - cx0) * kx + 0.5), int((cy1 - cy0) * ky + 0.5)};
  src.x = std::clamp(src.x, 0, srcW - 1);
  src.y = std::clamp(src.y, 0, srcH - 1);
  src.w = std::clamp(src.w, 1, srcW - src.x);
  src.h = std::clamp(src.h, 1, srcH - src.y);
  SDL_Rect dst{cx0, cy0, cx1 - cx0, cy1 - cy0};
  SDL_Rect whole{0, 0, srcW, srcH};
  bool cropped = api().crop && api().crop(id.c_str(), &whole, &src, &dst);
  if (!cropped) api().set(id.c_str(), &src, &dst);
  std::printf("[video] window %s%s: source %d,%d %dx%d of %dx%d -> %d,%d %dx%d\n", id.c_str(), cropped ? " (crop)" : "", src.x, src.y, src.w, src.h,
              srcW, srcH, dst.x, dst.y, dst.w, dst.h);
}

void VideoPlane::releaseWindow(const std::string& id) {
  if (id.empty()) return;
  std::lock_guard lock(g_mutex);
  auto at = std::lower_bound(g_pool.begin(), g_pool.end(), id, [](const std::string& a, const std::string& b) {
    return a.size() != b.size() ? a.size() < b.size() : a < b; // _Window_Id_2 before _Window_Id_10
  });
  g_pool.insert(at, id);
}

} // namespace rnwebos

// ---- Interposers for LG's NDL media library (webOS <= 25) ----------------------------------
// libNDL_media_impl links libSDL2 and calls these by name; the global symbol scope starts with
// this executable (they are exported with --export-dynamic-symbol), so NDL reaches these first.
using rnwebos::g_forMediaLibrary;
using rnwebos::g_mutex;
using rnwebos::g_ours;

namespace {
bool isOurs(const char* id) {
  std::lock_guard lock(g_mutex);
  return id && g_ours.count(id);
}
} // namespace

extern "C" __attribute__((visibility("default"))) const char* SDL_webOSCreateExportedWindow(int type) {
  {
    std::lock_guard lock(g_mutex);
    if (!g_forMediaLibrary.empty()) {
      std::printf("[video] media library asked for a window: %s\n", g_forMediaLibrary.c_str());
      return strdup(g_forMediaLibrary.c_str()); // the caller keeps it; tiny and rare
    }
  }
  return rnwebos::api().create ? rnwebos::api().create(type) : nullptr;
}

extern "C" __attribute__((visibility("default"))) SDL_bool SDL_webOSSetExportedWindow(const char* id, SDL_Rect* src, SDL_Rect* dst) {
  if (isOurs(id)) return SDL_TRUE; // our renderer places its windows
  return rnwebos::api().set ? rnwebos::api().set(id, src, dst) : SDL_FALSE;
}

extern "C" __attribute__((visibility("default"))) SDL_bool SDL_webOSExportedSetProperty(const char* id, const char* name, const char* value) {
  if (isOurs(id)) return SDL_TRUE;
  static auto real = reinterpret_cast<SDL_bool (*)(const char*, const char*, const char*)>(
      rnwebos::sdlLibrary() ? dlsym(rnwebos::sdlLibrary(), "SDL_webOSExportedSetProperty") : nullptr);
  return real ? real(id, name, value) : SDL_FALSE;
}

extern "C" __attribute__((visibility("default"))) void SDL_webOSDestroyExportedWindow(const char* id) {
  if (isOurs(id)) return; // destroyed by the renderer with its view
  if (rnwebos::api().destroy) rnwebos::api().destroy(id);
}

namespace rnwebos {

} // namespace rnwebos
