// SPDX-License-Identifier: MIT
#include "Starfish.h"

#include <dlfcn.h>

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <new>
#include <thread>
#include <utility>

#include <nlohmann/json.hpp>

using nlohmann::json;

namespace direct {
namespace {

// Methods are called by their exported names, as functions whose first argument is the object.
struct Library {
  using Event3 = void (*)(int, long long, const char*);
  using Event4 = void (*)(int, long long, const char*, void*);
  void (*construct)(void*, const char*) = nullptr; // webOS 1's takes no second argument and ignores it
  void (*destruct)(void*) = nullptr;
  bool (*load3)(void*, const char*, Event3) = nullptr;
  bool (*load4)(void*, const char*, Event4, void*) = nullptr;
  // A std::string is returned through a hidden first argument. Old ones (webOS 1-3.5) are a single
  // pointer to their characters.
  void (*feedNew)(std::string*, void*, const char*) = nullptr;
  void (*feedOld)(const char**, void*, const char*) = nullptr;
  void (*freeOld)(const char**) = nullptr;
  bool (*play)(void*) = nullptr;
  bool (*pause)(void*) = nullptr;
  bool (*seek)(void*, const char*) = nullptr;
  bool (*pushEos)(void*) = nullptr;
  bool (*unload)(void*) = nullptr;
  bool (*loaded)(void*) = nullptr;
  bool (*foreground)(void*) = nullptr;
  const char* (*mediaId)(void*) = nullptr;
  bool (*hdrInfo)(void*, const char*) = nullptr; // webOS 5+
  bool (*largest)(std::string codec, int* width, int* height, int* rate) = nullptr; // later ones
  bool window = false;                           // webOS 5+
  std::string problem;
};

template <typename F>
bool find(void* handle, F& f, const char* name) {
  f = reinterpret_cast<F>(dlsym(handle, name));
  return f != nullptr;
}

const Library& lib() {
  static const Library library = [] {
    Library l;
    void* h = dlopen("libplayerAPIs.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!h) {
      const char* why = dlerror();
      l.problem = std::string("LG's decoder library could not be loaded: ") + (why ? why : "");
      return l;
    }
    auto need = [&](bool found, const char* what) {
      if (!found && l.problem.empty()) l.problem = std::string("LG's decoder library has no ") + what;
    };
    need(find(h, l.construct, "_ZN17StarfishMediaAPIsC1EPKc") || find(h, l.construct, "_ZN17StarfishMediaAPIsC1Ev"), "constructor");
    need(find(h, l.destruct, "_ZN17StarfishMediaAPIsD1Ev"), "destructor");
    need(find(h, l.load4, "_ZN17StarfishMediaAPIs4LoadEPKcPFvixS1_PvES2_") | find(h, l.load3, "_ZN17StarfishMediaAPIs4LoadEPKcPFvixS1_E"), "Load");
    if (!find(h, l.feedNew, "_ZN17StarfishMediaAPIs4FeedB5cxx11EPKc")) {
      need(find(h, l.feedOld, "_ZN17StarfishMediaAPIs4FeedEPKc"), "Feed");
      find(h, l.freeOld, "_ZNSsD1Ev"); // (from its libstdc++)
    }
    need(find(h, l.play, "_ZN17StarfishMediaAPIs4PlayEv"), "Play");
    need(find(h, l.pause, "_ZN17StarfishMediaAPIs5PauseEv"), "Pause");
    need(find(h, l.seek, "_ZN17StarfishMediaAPIs4SeekEPKc"), "Seek");
    need(find(h, l.pushEos, "_ZN17StarfishMediaAPIs7pushEOSEv"), "pushEOS");
    need(find(h, l.unload, "_ZN17StarfishMediaAPIs6UnloadEv"), "Unload");
    need(find(h, l.loaded, "_ZN17StarfishMediaAPIs15isLoadCompletedEv"), "isLoadCompleted");
    find(h, l.foreground, "_ZN17StarfishMediaAPIs16notifyForegroundEv");
    find(h, l.mediaId, "_ZN17StarfishMediaAPIs10getMediaIDEv");
    find(h, l.hdrInfo, "_ZN17StarfishMediaAPIs10setHdrInfoEPKc");
    if (l.feedNew) find(h, l.largest, "_ZN3smp4util21getMaxVideoResolutionENSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEEPiS7_S7_");
    l.window = dlsym(h, "_ZN17StarfishMediaAPIs11setWindowIdEPKc") != nullptr;
    std::printf("[direct] decoder library: %s strings, Load with%s context, %s\n", l.feedNew ? "new" : "old", l.load4 ? "" : "out",
                l.window ? "video window" : "no video window");
    return l;
  }();
  return library;
}

// LG's "app switching control block": puts a player's picture on screen (webOS 2 - 4.5)
struct Acb {
  using Callback = void (*)(long, long, long, long, long, const char*);
  long (*create)() = nullptr;
  bool (*initialize)(long, int, const char*, Callback) = nullptr;
  bool (*setSinkType)(long, int) = nullptr;
  bool (*setMediaId)(long, const char*) = nullptr;
  int (*setState)(long, int, int, long*) = nullptr;
  int (*setVideoData)(long, const char*) = nullptr;
  int (*setWindow)(long, long, long, long, long, bool, long*) = nullptr;
  int (*finalize)(long) = nullptr;
  void (*destroy)(long) = nullptr;
  bool ok = false;
};
const Acb& acb() {
  static const Acb a = [] {
    Acb x;
    void* h = lib().window ? nullptr : dlopen("libAcbAPI.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!h) return x;
    x.ok = find(h, x.create, "AcbAPI_create") & find(h, x.initialize, "AcbAPI_initialize") & find(h, x.setSinkType, "AcbAPI_setSinkType") &
           find(h, x.setMediaId, "AcbAPI_setMediaId") & find(h, x.setState, "AcbAPI_setState") & find(h, x.setVideoData, "AcbAPI_setMediaVideoData") &
           find(h, x.setWindow, "AcbAPI_setDisplayWindow") & find(h, x.finalize, "AcbAPI_finalize") & find(h, x.destroy, "AcbAPI_destroy");
    return x;
  }();
  return a;
}
enum { kUnloaded, kLoaded, kPlaying, kPaused }; // ACB's play states
constexpr int kMsePlayer = 10, kForeground = 1;

const char* appId() {
  const char* id = std::getenv("APPID");
  return id ? id : "";
}

json loadMessage(const Format& f, const std::string& windowId, const TvInfo& tv) {
  const VideoFormat& v = f.video;
  json codec = {{"video", v.codec}};
  json es = {{"pauseAtDecodeTime", false}, {"ptsToDecode", 0}, {"seperatedPTS", true}, // (LG's spelling)
             {"videoWidth", v.width}, {"videoHeight", v.height}};
  json contents = {{"format", "RAW"}, {"provider", "react-native-webos"}};
  int rate = 60;
  if (v.rateNum > 0) {
    rate = int(std::ceil(double(v.rateNum) / v.rateDen - 0.01));
    es["videoFpsValue"] = v.rateNum;
    es["videoFpsScale"] = v.rateDen;
  }
  const bool large = v.codec != "H264" || v.width > 1920 || v.height > 1088;
  if (v.dolbyVision >= 0 && tv.dolbyVision)
    contents["DolbyHdrInfo"] = {{"trackType", "single"}, {"encryptionType", "clear"}, {"profileId", v.dolbyVision}};
  if (f.audio) {
    const AudioFormat& a = *f.audio;
    codec["audio"] = a.codec;
    if (a.codec == "AAC") contents["aacInfo"] = {{"channels", a.channels}, {"profile", 2}, {"format", "adts"}, {"frequency", a.rate / 1000.0}};
    if (a.codec == "PCM") contents["pcmInfo"] = {{"format", "S16LE"}, {"layout", "interleaved"}, {"channelMode", a.channels == 1 ? "mono" : "stereo"}, {"sampleRate", a.rate / 1000.0}};
    if (a.codec == "AC3 PLUS") {
      const bool atmos = a.atmos && tv.atmos;
      contents["ac3PlusInfo"] = {{"channels", a.channels + (atmos ? 2 : 0)}, {"frequency", a.rate / 1000.0}};
      if (atmos) contents["immersive"] = "ATMOS";
    }
  }
  contents["codec"] = codec;
  contents["esInfo"] = es;
  json option = {{"appId", appId()}, {"needAudio", f.audio.has_value()}, {"queryPosition", false}, {"lowDelayMode", false},
                 {"adaptiveStreaming", {{"audioOnly", false}, {"adaptiveResolution", true}, {"maxWidth", large ? 3840 : 1920}, {"maxHeight", large ? 2160 : 1080}, {"maxFrameRate", rate}}},
                 {"externalStreamingInfo", {{"contents", contents}, {"audioSync", true}, {"restartStreaming", false}, {"streamQualityInfo", true},
                   {"bufferingCtrInfo", {{"bufferMaxLevel", 0}, {"bufferMinLevel", 0}, {"preBufferByte", 0}, {"qBufferLevelAudio", 0}, {"qBufferLevelVideo", 0},
                     {"srcBufferLevelAudio", {{"minimum", 1}, {"maximum", 1 << 20}}}, {"srcBufferLevelVideo", {{"minimum", 1}, {"maximum", 8 << 20}}}}}}}};
  if (lib().window) option["windowId"] = windowId;
  return {{"args", json::array({{{"mediaTransportType", "BUFFERSTREAM"}, {"option", option}}})}};
}

Decoder::Session* g_session = nullptr; // for Load without a context
std::mutex g_sessionMutex;

} // namespace

// One load. LG's threads call back with it, perhaps late: a Session is never freed, only its player is.
struct Decoder::Session {
  std::mutex mutex;
  std::condition_variable changed;
  bool unloaded = false, quiet = false, ended = false;
  std::string error;
  std::atomic<int64_t> shown{kNone}; // decoder time
  std::atomic<bool> begun{false};
  void* player = nullptr; // its size isn't published: far more than it needs
  long block = -1;        // ACB's

  Session() {
    constexpr size_t kSize = 64 * 1024;
    if (posix_memalign(&player, 16, kSize) != 0) throw std::bad_alloc();
    std::memset(player, 0, kSize);
    lib().construct(player, nullptr);
    if (!acb().ok) return;
    block = acb().create();
    if (!acb().initialize(block, kMsePlayer, appId(), [](long, long, long, long, long, const char*) {})) {
      std::printf("[direct] ACB refused to start\n");
      acb().destroy(block);
      block = -1;
    }
  }
  void state(int s) {
    long task = 0;
    if (block >= 0) acb().setState(block, kForeground, s, &task);
  }
  void area(int x, int y, int w, int h) {
    long task = 0;
    if (block >= 0) acb().setWindow(block, x, y, w, h, x == 0 && y == 0 && w == 1920 && h == 1080, &task);
  }
  // when the player has loaded: gives it the screen
  void show(int x, int y, int w, int h) {
    if (block < 0) return;
    const char* id = lib().mediaId ? lib().mediaId(player) : nullptr;
    acb().setSinkType(block, 0);
    acb().setMediaId(block, id ? id : "");
    state(kLoaded);
    area(x, y, w, h);
    std::printf("[direct] ACB: media %s at %d,%d %dx%d\n", id ? id : "(none)", x, y, w, h);
  }
  void close() {
    // unloading one that still loads can crash webOS 1
    for (int i = 0; i < 30 && !lib().loaded(player); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    state(kUnloaded);
    lib().unload(player);
    std::unique_lock lock(mutex);
    const bool done = changed.wait_for(lock, std::chrono::seconds(5), [this] { return unloaded; });
    quiet = true;
    lock.unlock();
    if (block >= 0) {
      acb().finalize(block);
      acb().destroy(block);
    }
    if (!done) {
      std::printf("[direct] the TV's player did not unload in time\n"); // it may still run: leave it be
      return;
    }
    lib().destruct(player);
    std::free(player);
    player = nullptr;
  }
  static void onEvent(int type, long long number, const char* text, void* context) {
    auto& s = *static_cast<Session*>(context);
    if (type == 0) { // a picture shown: its time, ns
      s.shown = number / 1000;
      if (!s.begun.exchange(true)) std::printf("[direct] first picture at %.3f s\n", number / 1e9);
      return;
    }
    std::lock_guard lock(s.mutex);
    const int later = lib().load4 ? 1 : 0; // webOS 1 and 2 number these one lower
    if (type == 22 + later) { // unloaded
      s.unloaded = true;
      s.changed.notify_all();
    }
    if (s.quiet) return;
    if (type > 2 && type < 41) std::printf("[direct] event %d %lld %.200s\n", type, number, text ? text : "");
    if (type == 4 && s.block >= 0 && text) acb().setVideoData(s.block, text);
    // 0xF001 (its buffer is full) and 0xF002 (it ran dry) come this way too, and are no errors
    if (type == 18 && number != 0xF001 && number != 0xF002 && s.error.empty()) s.error = "the TV's decoder reported error " + std::to_string(number) + (text && *text ? std::string(": ") + text : "");
    if (type == 27 + later || (text && std::strstr(text, "endOfStream"))) s.ended = true;
  }
  static void onEventWithoutContext(int type, long long number, const char* text) {
    Session* s;
    {
      std::lock_guard lock(g_sessionMutex);
      s = g_session;
    }
    if (s) onEvent(type, number, text, s);
  }
};

std::string Decoder::unavailable() { return lib().problem; }
bool Decoder::needsWindow() { return lib().window; }
bool Decoder::dolbyVision() { return lib().feedNew != nullptr; } // before, the one-layer kinds but 5 never start (docs/notes.md)
bool Decoder::decodes(const char* codec) {
  if (!std::strcmp(codec, "H264")) return true;
  if (!std::strcmp(codec, "H265")) return lib().load4 != nullptr; // webOS 3+; before, few TVs
  int w = 0, h = 0, rate = 0;
  return lib().largest && (!std::strcmp(codec, "VP9") || !std::strcmp(codec, "AV1")) && lib().largest(codec, &w, &h, &rate) && w >= 1920;
}

void Decoder::largest(const char* codec, int& width, int& height, int& rate) {
  // asked of the TV where it says (later ones); else UHD at 60, or full HD before webOS 3
  width = lib().load4 ? 3840 : 1920, height = lib().load4 ? 2160 : 1080, rate = 60;
  int w = 0, h = 0, r = 0;
  if (lib().largest && lib().largest(codec, &w, &h, &r) && w >= 1280 && h >= 720) {
    width = w, height = h;
    rate = r >= 24 && r <= 240 ? r : 60;
  }
}

bool Decoder::load(const Format& format, std::string& error) {
  unload();
  if (!(error = lib().problem).empty()) return false;
  // PCM skips the decoder's delay and is heard early on webOS 4 and later (docs/notes.md)
  delay_ = audioDelay_ != kNone ? audioDelay_ : format.audio && format.audio->codec == "PCM" && lib().feedNew ? 400000 : 0;
  Format timed = format;
  if (speed_ != 1 && timed.video.rateNum > 0) {
    const double shown = std::min(60., double(timed.video.rateNum) / timed.video.rateDen * speed_);
    timed.video.rateNum = int(std::lround(shown * 1000));
    timed.video.rateDen = 1000;
  }
  const std::string message = loadMessage(timed, windowId_, tv_).dump();
  std::printf("[direct] load %s\n", message.c_str());
  auto* s = new Session();
  if (lib().foreground) lib().foreground(s->player);
  bool ok;
  if (lib().load4) {
    ok = lib().load4(s->player, message.c_str(), &Session::onEvent, s);
  } else {
    {
      std::lock_guard lock(g_sessionMutex);
      g_session = s;
    }
    ok = lib().load3(s->player, message.c_str(), &Session::onEventWithoutContext);
  }
  if (!ok) {
    error = "the TV's player refused the media";
    std::lock_guard lock(s->mutex);
    s->quiet = true; // (not freed: whether it is done isn't known)
    return false;
  }
  if (lib().hdrInfo && !format.video.hdr.empty())
    std::printf("[direct] HDR %s: %d\n", format.video.hdr.c_str(), lib().hdrInfo(s->player, format.video.hdr.c_str()));
  origin_ = kNone;
  fed_ = started_ = paused_ = false;
  refusals_ = 0;
  session_ = s;
  return true;
}

void Decoder::unload() {
  if (Session* s = std::exchange(session_, nullptr)) s->close();
}

// Play() before the player has loaded does nothing; before it has a picture, its clock runs ahead.
void Decoder::start() {
  if (started_ || paused_ || !fed_ || !lib().loaded(session_->player)) return;
  started_ = true;
  session_->show(x_, y_, w_, h_);
  std::printf("[direct] play: %d\n", lib().play(session_->player));
  session_->state(kPlaying);
}

void Decoder::poll() {
  if (session_) start();
}

Decoder::Fed Decoder::feed(const Packet& p) {
  if (!session_) return Fed::Failed;
  start();
  // the decoder's clock starts at 0
  if (origin_ == kNone) origin_ = p.pts > 1000000 ? p.pts - 100000 : 0;
  char message[160];
  std::snprintf(message, sizeof message, "{\"bufferAddr\":\"%p\",\"bufferSize\":%zu,\"pts\":%lld,\"esData\":%d}", static_cast<const void*>(p.data.data()), p.data.size(),
                static_cast<long long>(std::max<int64_t>(0, int64_t(double(p.pts - origin_) / speed_) + (p.kind == Kind::Audio ? delay_ : 0)) * 1000), p.kind == Kind::Video ? 1 : 2);
  bool ok, full;
  char refusal[80] = "";
  auto judge = [&](const char* reply) {
    ok = std::strstr(reply, "Ok") != nullptr;
    full = std::strstr(reply, "BufferFull") != nullptr;
    if (!ok) std::snprintf(refusal, sizeof refusal, "%s", reply);
  };
  if (lib().feedNew) {
    alignas(std::string) unsigned char room[sizeof(std::string)];
    auto* reply = reinterpret_cast<std::string*>(room);
    lib().feedNew(reply, session_->player, message);
    judge(reply->c_str());
    reply->~basic_string();
  } else {
    const char* reply = nullptr;
    lib().feedOld(&reply, session_->player, message);
    judge(reply ? reply : "");
    if (reply && lib().freeOld) lib().freeOld(&reply);
  }
  if (ok) {
    refusals_ = 0;
    if (p.kind == Kind::Video) fed_ = true;
    start();
    return Fed::Yes;
  }
  // full; or briefly not taking data, as just after a load or around a seek
  if (!full && ++refusals_ > 400) {
    std::printf("[direct] feed refused: %s\n", refusal);
    return Fed::Failed;
  }
  return Fed::Full;
}

// webOS 4 doesn't seek reliably when it is fed
bool Decoder::canSeek() const { return session_ && started_ && !refused_ && !(lib().feedNew && !lib().window); }

bool Decoder::seek(int64_t pts) {
  if (!canSeek()) return false;
  if (!lib().seek(session_->player, std::to_string(int64_t(double(std::max<int64_t>(0, pts)) / speed_ / 1000)).c_str())) {
    refused_ = true; // webOS 1: asking again after every load would never end
    return false;
  }
  origin_ = 0; // from here the decoder runs on the media's own time
  session_->shown = kNone;
  session_->begun = false; // (says which picture comes first)
  return true;
}

bool Decoder::pause(bool paused) {
  paused_ = paused;
  if (!session_) return true;
  if (!started_) { // it starts when it can
    start();
    return true;
  }
  const bool ok = paused ? lib().pause(session_->player) : lib().play(session_->player);
  session_->state(paused ? kPaused : kPlaying);
  return ok;
}

void Decoder::finish() {
  if (session_) lib().pushEos(session_->player);
}
bool Decoder::ended() const {
  if (!session_) return false;
  std::lock_guard lock(session_->mutex);
  return session_->ended;
}
std::string Decoder::error() const {
  if (!session_) return {};
  std::lock_guard lock(session_->mutex);
  return session_->error;
}
int64_t Decoder::position() const {
  if (!session_ || origin_ == kNone) return kNone;
  const int64_t shown = session_->shown;
  return shown == kNone ? kNone : int64_t(double(shown) * speed_) + origin_;
}
void Decoder::setArea(int x, int y, int w, int h) {
  if (x == x_ && y == y_ && w == w_ && h == h_) return;
  x_ = x; y_ = y; w_ = w; h_ = h;
  if (session_ && started_) session_->area(x, y, w, h);
}

} // namespace direct
