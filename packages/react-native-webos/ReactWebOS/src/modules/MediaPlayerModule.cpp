#include "MediaPlayerModule.h"
#include "../platform/HttpsBridge.h"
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
  int (*loadWithOption)(const char*, const char*) = nullptr; // webOS 3+
  int (*load)(const char*, const char*) = nullptr;           // webOS 1-2: NDL adds the appId itself
  int (*stop)() = nullptr;                                   // webOS 1 has Stop, not Unload
  int (*play)() = nullptr;
  int (*pause)() = nullptr;
  int (*seekTo)(long long) = nullptr;
  int (*unload)() = nullptr;
  // x, y, w, h, mode. webOS 5+: 0 = window. Before webOS 5 (no SetPlayer): 1 = window, 2 = full
  // screen, anything else is refused
  int (*setDisplayWindow)(int, int, int, int, int) = nullptr;
  const char* (*getError)() = nullptr; // NDL_MediaGetError: why the last call failed (every release)
  int (*selectTrack)(const char*, int) = nullptr;   // type ("audio", "subtitle", ...), track index
  int (*setSubtitleEnable)(bool) = nullptr;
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
    NDL_SYM(load, "NDL_MediaLoad");
    NDL_SYM(getError, "NDL_MediaGetError");
    NDL_SYM(stop, "NDL_MediaStop");
    NDL_SYM(setDisplayWindow, "NDL_MediaSetDisplayWindow");
    NDL_SYM(selectTrack, "NDL_MediaSelectTrack");
    NDL_SYM(setSubtitleEnable, "NDL_MediaSetSubtitleEnable");
#undef NDL_SYM
    // Optional: NDL_MediaUnsubscribeEvents (webOS 26+); NDL_MediaSetPlayer (webOS 5+; before it NDL
    // has one global player, so one <Video> at a time); LoadWithOption (webOS 3+); Unload (webOS 2+).
    // Before webOS 5 NDL places the picture itself on SetDisplayWindow (ACB on 2-4.x, the TV display
    // service on 1).
    x.ok = (x.initWithWindowId || x.init) && x.subscribeEvents && (x.loadWithOption || x.load) && x.play &&
           x.pause && x.seekTo && (x.unload || x.stop);
    std::printf("[media] NDL media %s (%s, %s, %s)\n", x.ok ? "ready" : "incomplete",
                x.initWithWindowId ? "init with window id" : "init via SDL window",
                x.setPlayer ? "several players" : "one player", x.loadWithOption ? "load with option" : "plain load");
    return x;
  }();
  return n;
}

const char* lastError() {
  const char* e = ndl().getError ? ndl().getError() : nullptr;
  return e && *e ? e : "no reason given";
}

constexpr int kSlots = 5;
std::recursive_mutex g_mutex;           // NDL selects the player globally: SetPlayer + call together
bool g_inUse[kSlots] = {};
bool g_initialized[kSlots] = {};        // NDL init is per slot and kept for the process lifetime
std::string g_initWindow[kSlots];       // the window each slot was initialised with
MediaPlayerModule::EmitEvent g_emit;
std::mutex g_listenMutex;                                 // native listeners, set and called under it
std::function<void(const char*)> g_native[kSlots];

// Media events in the runtime log: every state change, and the position every ~5 s
void logEvent(int slot, const char* json) {
  static int ticks[kSlots] = {};
  bool periodic = std::strstr(json, "currentTime") || std::strstr(json, "bufferRange");
  if (periodic && ticks[slot]++ % 20 != 0) return;
  std::printf("[media] slot %d event %.*s\n", slot, periodic ? 200 : 2000, json);
  std::fflush(stdout);
}

template <int S>
void onEvent(char* json) {
  if (!json) return;
  logEvent(S, json);
  {
    std::lock_guard lock(g_listenMutex);
    if (g_native[S]) {
      g_native[S](json);
      return;
    }
  }
  if (g_emit) g_emit(S, json);
}
void (*const kTrampolines[kSlots])(char*) = {onEvent<0>, onEvent<1>, onEvent<2>, onEvent<3>, onEvent<4>};

int createSlot(const std::string& windowId) {
  const Ndl& n = ndl();
  if (!n.ok) return -1;
  std::lock_guard lock(g_mutex);
  int slot = -1;
  const int slots = n.setPlayer ? kSlots : 1;
  // a slot NDL already knows with this window, else a fresh one, else any free one (NDL keeps the
  // window of its first init: a slot with another window fails to play, error 104)
  for (int i = 0; i < slots && slot < 0; ++i)
    if (!g_inUse[i] && g_initialized[i] && g_initWindow[i] == windowId) slot = i;
  for (int i = 0; i < slots && slot < 0; ++i)
    if (!g_inUse[i] && !g_initialized[i]) slot = i;
  for (int i = 0; i < slots && slot < 0; ++i)
    if (!g_inUse[i]) slot = i;
  if (slot < 0) {
    std::fprintf(stderr, "[media] no free player (%d on this TV)\n", slots);
    return -1;
  }
  if (n.setPlayer && n.setPlayer(slot) != 0) return -1;
  VideoPlane::setWindowForMediaLibrary(windowId); // older NDL asks SDL for its window
  if (!g_initialized[slot]) {
    // webOS 26: hand NDL our exported window. Older NDL finds the window through SDL itself (we
    // are an SDL app); the window still reaches the pipeline as option.windowId in the payload.
    int r = n.initWithWindowId ? n.initWithWindowId(0, windowId.empty() ? nullptr : windowId.c_str()) : n.init(0);
    if (r != 0) {
      std::fprintf(stderr, "[media] NDL init (slot %d, window %s) failed: %s\n", slot, windowId.c_str(), lastError());
      return -1;
    }
    g_initialized[slot] = true;
    g_initWindow[slot] = windowId;
  }
  n.subscribeEvents(kTrampolines[slot]);
  g_inUse[slot] = true;
  std::printf("[media] slot %d for window %s\n", slot, windowId.c_str());
  return slot;
}

bool onSlot(int slot, const std::function<int()>& op, const char* what = "call") {
  const Ndl& n = ndl();
  if (!n.ok || slot < 0 || slot >= kSlots) return false;
  std::lock_guard lock(g_mutex);
  if (!g_inUse[slot] || (n.setPlayer && n.setPlayer(slot) != 0)) return false;
  int r = op();
  if (r != 0) { std::printf("[media] slot %d %s -> %d: %s\n", slot, what, r, lastError()); std::fflush(stdout); }
  return r == 0;
}

bool loadSlot(int slot, std::string uri, const std::string& payload) {
  // webOS 1's NDL (Stop, no Unload) fetches http: only: give it HTTPS through the loopback bridge
  if (ndl().stop && !ndl().unload && uri.rfind("https://", 0) == 0) {
    std::string local = HttpsBridge::localUrl(uri);
    if (!local.empty()) {
      std::printf("[media] %s via %s\n", uri.c_str(), local.c_str());
      uri = local;
    }
  }
  std::printf("[media] load slot %d %s %s\n", slot, uri.c_str(), payload.c_str());
  // the window this player plays in (older NDL may ask SDL again when it loads)
  auto w = payload.find("\"windowId\":\"");
  if (w != std::string::npos) VideoPlane::setWindowForMediaLibrary(payload.substr(w + 12, payload.find('"', w + 12) - (w + 12)));
  return onSlot(slot, [&] {
    const Ndl& n = ndl();
    return n.loadWithOption ? n.loadWithOption(uri.c_str(), payload.c_str()) : n.load(uri.c_str(), nullptr);
  }, "load");
}

void releaseSlot(int slot) {
  if (ndl().unsubscribeEvents) onSlot(slot, [] { return ndl().unsubscribeEvents(); });
  {
    std::lock_guard lock(g_listenMutex);
    if (slot >= 0 && slot < kSlots) g_native[slot] = nullptr;
  }
  std::lock_guard lock(g_mutex);
  if (slot >= 0 && slot < kSlots) g_inUse[slot] = false;
}

std::vector<std::string> listArg(jsi::Runtime& rt, const jsi::Value* a, size_t c, size_t i) {
  std::vector<std::string> out;
  if (i >= c || !a[i].isObject() || !a[i].getObject(rt).isArray(rt)) return out;
  jsi::Array list = a[i].getObject(rt).getArray(rt);
  for (size_t k = 0, n = list.size(rt); k < n; ++k) out.push_back(list.getValueAtIndex(rt, k).toString(rt).utf8(rt));
  return out;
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
  // NDL takes the rectangle in the 1920x1080 app space
  const int mode = n.setPlayer ? 0 : 1;
  bool ok = onSlot(slot, [&] { return n.setDisplayWindow(x, y, w, h, mode); }, "display window");
  std::printf("[media] slot %d display window %d,%d %dx%d -> %s\n", slot, x, y, w, h, ok ? "ok" : "failed");
}

MediaPlayerModule::MediaPlayerModule(std::shared_ptr<react::CallInvoker> jsInvoker, EmitEvent emit)
    : TurboModule(kModuleName, std::move(jsInvoker)) {
  g_emit = std::move(emit);

  methodMap_["create"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    return jsi::Value(createSlot(strArg(rt, a, c, 0)));
  }};
  methodMap_["load"] = MethodMetadata{3, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    return jsi::Value(loadSlot(int(numArg(a, c, 0)), strArg(rt, a, c, 1), strArg(rt, a, c, 2)));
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
    return jsi::Value(onSlot(int(numArg(a, c, 0)), [] { return ndl().unload ? ndl().unload() : ndl().stop(); }));
  }};
  // serveText(text, 'm3u8' | 'mpd'): a URL the player can load that playlist from, or ''
  methodMap_["serveText"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    return jsi::String::createFromUtf8(rt, HttpsBridge::textUrl(strArg(rt, a, c, 0), strArg(rt, a, c, 1)));
  }};
  // relayUrl(url, ["Name: value"]): a local URL that passes POSTs on to url with those headers, or ''
  methodMap_["relayUrl"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    return jsi::String::createFromUtf8(rt, HttpsBridge::relayUrl(strArg(rt, a, c, 0), listArg(rt, a, c, 1)));
  }};
  // proxyUrl(url, ["Name: value"]): a local URL of the media at url, requested with those headers, or ''
  methodMap_["proxyUrl"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    return jsi::String::createFromUtf8(rt, HttpsBridge::proxyUrl(strArg(rt, a, c, 0), listArg(rt, a, c, 1)));
  }};
  // selectTrack(slot, type, index): "audio" or "subtitle" track of the loaded media
  methodMap_["selectTrack"] = MethodMetadata{3, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    std::string type = strArg(rt, a, c, 1);
    int index = int(numArg(a, c, 2));
    if (!ndl().selectTrack) return jsi::Value(false);
    bool ok = onSlot(int(numArg(a, c, 0)), [&] { return ndl().selectTrack(type.c_str(), index); }, "select track");
    std::printf("[media] slot %d select %s track %d -> %s\n", int(numArg(a, c, 0)), type.c_str(), index, ok ? "ok" : "failed");
    return jsi::Value(ok);
  }};
  methodMap_["setSubtitleEnable"] = MethodMetadata{2, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    bool on = c > 1 && a[1].isBool() && a[1].getBool();
    if (!ndl().setSubtitleEnable) return jsi::Value(false);
    return jsi::Value(onSlot(int(numArg(a, c, 0)), [on] { return ndl().setSubtitleEnable(on); }, "subtitles"));
  }};
  // Frees the slot. Init is kept (LG's plugin found NDL_MediaQuit unsafe while callbacks run).
  methodMap_["release"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value* a, size_t c) -> jsi::Value {
    releaseSlot(int(numArg(a, c, 0)));
    return jsi::Value::undefined();
  }};
}

namespace NativeMedia {
int create(const std::string& windowId, std::function<void(const char*)> onEvent) {
  // the listener is in place before NDL can send anything for the slot
  std::lock_guard lock(g_mutex);
  int slot = createSlot(windowId);
  if (slot >= 0) {
    std::lock_guard listen(g_listenMutex);
    g_native[slot] = std::move(onEvent);
  }
  return slot;
}
bool load(int slot, const std::string& uri, const std::string& payload) { return loadSlot(slot, uri, payload); }
bool play(int slot) { return onSlot(slot, [] { return ndl().play(); }, "play"); }
bool pause(int slot) { return onSlot(slot, [] { return ndl().pause(); }, "pause"); }
bool seek(int slot, long long ms) { return onSlot(slot, [ms] { return ndl().seekTo(ms); }, "seek"); }
bool unload(int slot) { return onSlot(slot, [] { return ndl().unload ? ndl().unload() : ndl().stop(); }, "unload"); }
void release(int slot) { releaseSlot(slot); }
} // namespace NativeMedia

void releaseAllMedia() {
  const Ndl& n = ndl();
  if (!n.ok) return;
  {
    std::lock_guard listen(g_listenMutex);
    for (auto& l : g_native) l = nullptr;
  }
  std::lock_guard lock(g_mutex);
  g_emit = nullptr; // JS is going away
  for (int slot = 0; slot < kSlots; ++slot) {
    if (!g_inUse[slot]) continue;
    if (n.setPlayer) n.setPlayer(slot);
    if (n.unsubscribeEvents) n.unsubscribeEvents();
    if (n.unload) n.unload();
    else if (n.stop) n.stop();
    g_inUse[slot] = false;
    std::printf("[media] slot %d released (app closing)\n", slot);
  }
}

} // namespace rnwebos
