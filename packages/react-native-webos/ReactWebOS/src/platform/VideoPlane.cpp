#include "VideoPlane.h"
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <cstdio>

namespace rnwebos {
namespace {
struct Api {
  const char* (*create)(int) = nullptr;
  SDL_bool (*set)(const char*, SDL_Rect*, SDL_Rect*) = nullptr;
  void (*destroy)(const char*) = nullptr;
};
const Api& api() {
  static Api a = [] {
    Api x;
    x.create = reinterpret_cast<decltype(x.create)>(dlsym(RTLD_DEFAULT, "SDL_webOSCreateExportedWindow"));
    x.set = reinterpret_cast<decltype(x.set)>(dlsym(RTLD_DEFAULT, "SDL_webOSSetExportedWindow"));
    x.destroy = reinterpret_cast<decltype(x.destroy)>(dlsym(RTLD_DEFAULT, "SDL_webOSDestroyExportedWindow"));
    std::printf("[video] exported video window %s\n", x.create && x.set && x.destroy ? "available" : "unavailable (fullscreen video)");
    return x;
  }();
  return a;
}
} // namespace

bool VideoPlane::available() {
  const auto& a = api();
  return a.create && a.set && a.destroy;
}

std::string VideoPlane::createWindow() {
  if (!available()) return {};
  const char* id = api().create(0 /* video */);
  std::printf("[video] window %s\n", id ? id : "(null)");
  return id ? std::string(id) : std::string(); // copy: SDL owns the returned string
}

void VideoPlane::setWindow(const std::string& id, int srcW, int srcH, int x, int y, int w, int h) {
  if (id.empty() || !available()) return;
  SDL_Rect src{0, 0, srcW, srcH}, dst{x, y, w, h};
  api().set(id.c_str(), &src, &dst);
}

void VideoPlane::destroyWindow(const std::string& id) {
  if (!id.empty() && available()) api().destroy(id.c_str());
}

} // namespace rnwebos
