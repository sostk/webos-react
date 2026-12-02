#include "MediaPlayerModule.h"
#include "../platform/VideoPlane.h"
#include <dlfcn.h>
#include <jsi/jsi.h>
#include <cstdio>
#include <cstring>
#include <mutex>

using namespace facebook;

namespace rnwebos {
namespace {

// NDL_media C API (no public header; signatures as LG's plugins use them)
struct Ndl {
  int (*setPlayer)(int) = nullptr;
  int (*initWithWindowId)(int, const char*) = nullptr; // webOS 26+
  int (*init)(int) = nullptr;                          // webOS <= 25: NDL asks our SDL for the window
  int (*subscribeEvents)(void (*)(char*)) = nullptr;
  int (*unsubscribeEvents)() = nullptr;
  int (*loadWithOption)(const char*, const char*) = nullptr;
  int (*play)() = nullptr;
  int (*pause)() = nullptr;
  int (*seekTo)(long long) = nullptr;
  int (*unload)() = nullptr;
  int (*setDisplayWindow)(int, int, int, int, int) = nullptr; // x, y, w, h, fullscreen
  bool ok = false;
};

const Ndl& ndl() {
  static Ndl n = [] {
    Ndl x;
    void* h = dlopen("libNDL_media.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!h) {
      std::fprintf(stderr, "[media] libNDL_media.so.1 not available: %s\n", dlerror());
      return x;
    }
#define NDL_SYM(f, name) x.f = reinterpret_cast<decltype(x.f)>(dlsym(h, name))
    NDL_SYM(setPlayer, "NDL_MediaSetPlayer");
    NDL_SYM(initWithWindowId, "NDL_MediaInitWithWindowId");
    NDL_SYM(init, "NDL_MediaInit");
    NDL_SYM(subscribeEvents, "NDL_MediaSubscribeEvents");
    NDL_SYM(unsubscribeEvents, "NDL_MediaUnsubscribeEvents");
    NDL_SYM(loadWithOption, "NDL_MediaLoadWithOption");
    NDL_SYM(play, "NDL_MediaPlay");
    NDL_SYM(pause, "NDL_MediaPause");
    NDL_SYM(seekTo, "NDL_MediaSeekTo");
    NDL_SYM(unload, "NDL_MediaUnload");
    NDL_SYM(setDisplayWindow, "NDL_MediaSetDisplayWindow");
#undef NDL_SYM
    // NDL_MediaUnsubscribeEvents only exists from webOS 26; it is optional
    x.ok = x.setPlayer && (x.initWithWindowId || x.init) && x.subscribeEvents && x.loadWithOption &&
           x.play && x.pause && x.seekTo && x.unload;
    std::printf("[media] NDL media %s (%s)\n", x.ok ? "ready" : "incomplete",
                x.initWithWindowId ? "init with window id" : "init via SDL window");
    return x;
  }();
  return n;
}

constexpr int kSlots = 5;
std::recursive_mutex g_mutex;           // NDL selects the player globally: SetPlayer + call together
bool g_inUse[kSlots] = {};
bool g_initialized[kSlots] = {};        // NDL init is per slot and kept for the process lifetime
MediaPlayerModule::EmitEvent g_emit;

// Media events in the runtime log: every state change, and the position every ~5 s
void logEvent(int slot, const char* json) {
  static int ticks[kSlots] = {};
  if (std::strstr(json, "currentTime") && ticks[slot]++ % 20 != 0) return;
  std::printf("[media] slot %d event %.200s\n", slot, json);
  std::fflush(stdout);
}

template <int S>
void onEvent(char* json) {
  if (!json) return;
  logEvent(S, json);
  if (g_emit) g_emit(S, json);
}
void (*const kTrampolines[kSlots])(char*) = {onEvent<0>, onEvent<1>, onEvent<2>, onEvent<3>, onEvent<4>};

int createSlot(const std::string& windowId) {
  const Ndl& n = ndl();
  if (!n.ok) return -1;
  std::lock_guard lock(g_mutex);
  int slot = -1;
  for (int i = 0; i < kSlots && slot < 0; ++i)
    if (!g_inUse[i]) slot = i;
  if (slot < 0 || n.setPlayer(slot) != 0) return -1;
  VideoPlane::setWindowForMediaLibrary(windowId); // older NDL asks SDL for its window
  if (!g_initialized[slot]) {
    // webOS 26: hand NDL our exported window. Older NDL finds the window through SDL itself (we
    // are an SDL app); the window still reaches the pipeline as option.windowId in the payload.
    int r = n.initWithWindowId ? n.initWithWindowId(0, windowId.empty() ? nullptr : windowId.c_str()) : n.init(0);
    if (r != 0) {
      std::fprintf(stderr, "[media] NDL init (slot %d, window %s) failed\n", slot, windowId.c_str());
      return -1;
    }
    g_initialized[slot] = true;
  }
  n.subscribeEvents(kTrampolines[slot]);
  g_inUse[slot] = true;
  std::printf("[media] slot %d for window %s\n", slot, windowId.c_str());
  return slot;
}

bool onSlot(int slot, const std::function<int()>& op) {
  const Ndl& n = ndl();
  if (!n.ok || slot < 0 || slot >= kSlots) return false;
  std::lock_guard lock(g_mutex);
  if (!g_inUse[slot] || n.setPlayer(slot) != 0) return false;
  return op() == 0;
}

std::string strArg(jsi::Runtime& rt, const jsi::Value* a, size_t c, size_t i) {
  return c > i && a[i].isString() ? a[i].getString(rt).utf8(rt) : std::string();
}
double numArg(const jsi::Value* a, size_t c, size_t i) { return c > i && a[i].isNumber() ? a[i].getNumber() : -1.0; }

} // namespace

void ndlPlaceVideo(int slot, int x, int y, int w, int h) {
  const Ndl& n = ndl();
  // only where there are no exported windows to place (webOS 4): elsewhere the renderer places
  // the window NDL plays in (ours, through the SDL interposers or NDL_MediaInitWithWindowId)
  if (!n.ok || n.initWithWindowId || !n.setDisplayWindow || VideoPlane::available()) return;
  bool ok = onSlot(slot, [&] { return n.setDisplayWindow(x, y, w, h, 0); });
  std::printf("[media] slot %d display window %d,%d %dx%d -> %s\n", slot, x, y, w, h, ok ? "ok" : "failed");
}

MediaPlayerModule::MediaPlayerModule(std::shared_ptr<react::CallInvoker> jsInvoker, EmitEvent emit)
    : TurboModule(kModuleName, std::move(jsInvoker)) {
  g_emit = std::move(emit);

  methodMap_["create"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    return jsi::Value(createSlot(strArg(rt, a, c, 0)));
  }};
  methodMap_["load"] = MethodMetadata{3, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    std::string uri = strArg(rt, a, c, 1), payload = strArg(rt, a, c, 2);
    std::printf("[media] load slot %d %s %s\n", int(numArg(a, c, 0)), uri.c_str(), payload.c_str());
    // the window this player plays in (older NDL may ask SDL again when it loads)
    auto w = payload.find("\"windowId\":\"");
    if (w != std::string::npos) VideoPlane::setWindowForMediaLibrary(payload.substr(w + 12, payload.find('"', w + 12) - (w + 12)));
    return jsi::Value(onSlot(int(numArg(a, c, 0)), [&] { return ndl().loadWithOption(uri.c_str(), payload.c_str()); }));
  }};
  methodMap_["play"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    return jsi::Value(onSlot(int(numArg(a, c, 0)), [] { return ndl().play(); }));
  }};
  methodMap_["pause"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    return jsi::Value(onSlot(int(numArg(a, c, 0)), [] { return ndl().pause(); }));
  }};
  methodMap_["seek"] = MethodMetadata{2, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    long long ms = (long long)numArg(a, c, 1);
    return jsi::Value(onSlot(int(numArg(a, c, 0)), [ms] { return ndl().seekTo(ms); }));
  }};
  methodMap_["unload"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    return jsi::Value(onSlot(int(numArg(a, c, 0)), [] { return ndl().unload(); }));
  }};
  // Frees the slot. Init is kept (LG's plugin found NDL_MediaQuit unsafe while callbacks run).
  methodMap_["release"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    int slot = int(numArg(a, c, 0));
    if (ndl().unsubscribeEvents) onSlot(slot, [] { return ndl().unsubscribeEvents(); });
    std::lock_guard lock(g_mutex);
    if (slot >= 0 && slot < kSlots) g_inUse[slot] = false;
    return jsi::Value::undefined();
  }};
}

} // namespace rnwebos
