#include "LottieRenderer.h"
#include "../components/lottie/LottieAnimationView.h"
#include <dlfcn.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thorvg_capi.h>
#include <react/http/IHttpClient.h>

using namespace facebook::react;

namespace rnwebos {

namespace {
// ThorVG's C API, from libthorvg.so (dlopened: only apps with lottie-react-native ship it)
struct Tvg {
#define TVG_FN(name) decltype(&::name) name = nullptr;
  TVG_FN(tvg_engine_init)
  TVG_FN(tvg_swcanvas_create)
  TVG_FN(tvg_swcanvas_set_target)
  TVG_FN(tvg_canvas_add)
  TVG_FN(tvg_canvas_update)
  TVG_FN(tvg_canvas_draw)
  TVG_FN(tvg_canvas_sync)
  TVG_FN(tvg_canvas_destroy)
  TVG_FN(tvg_lottie_animation_new)
  TVG_FN(tvg_animation_get_picture)
  TVG_FN(tvg_animation_set_frame)
  TVG_FN(tvg_animation_get_total_frame)
  TVG_FN(tvg_animation_get_duration)
  TVG_FN(tvg_animation_del)
  TVG_FN(tvg_picture_load_data)
  TVG_FN(tvg_picture_get_size)
  TVG_FN(tvg_picture_set_size)
  TVG_FN(tvg_paint_translate)
#undef TVG_FN
} tvg;
enum class Lib { Unknown, Loaded, Missing } g_lib = Lib::Unknown;
std::string g_libError;
// Largest frame rendered: a full-screen animation at 1080p (8 MB); bigger views are scaled up.
constexpr int kMaxPixels = 1920 * 1080;
} // namespace

struct LottieRenderer::View {
  std::shared_ptr<const LottieAnimationViewEventEmitter> emitter;
  std::string source;      // what is loaded (or loading): the JSON, or "url:..."/"name:..."
  uint64_t loadId = 0;
  bool loaded = false;
  Tvg_Animation anim = nullptr;
  Tvg_Paint picture = nullptr;  // owned by anim
  float total = 0, fps = 30, width = 0, height = 0;
  Tvg_Canvas canvas = nullptr;
  std::vector<uint32_t> pixels;
  int pw = 0, ph = 0;           // canvas size in pixels
  int texW = 0, texH = 0;
  bool layoutDirty = true;
  std::string resizeMode = "contain";
  float speed = 1, progress = 0;
  bool loop = true, autoPlay = false, autoPlayed = false;
  bool playing = false;
  float from = 0, to = 0;       // the segment being played, in frames
  double startedAt = 0;         // when playing (re)started, at frame startFrame
  float startFrame = 0;
  float frameNo = 0, drawnFrame = -1;
  Frame out;

  ~View() {
    if (canvas) tvg.tvg_canvas_destroy(canvas); // releases its reference to the picture
    if (anim) tvg.tvg_animation_del(anim);
    if (out.texture) glDeleteTextures(1, &out.texture);
  }
};

LottieRenderer::LottieRenderer() = default;
LottieRenderer::~LottieRenderer() = default;

bool LottieRenderer::loadLibrary() {
  if (g_lib != Lib::Unknown) return g_lib == Lib::Loaded;
  g_lib = Lib::Missing;
  std::string path = appDir_ + "/lib/modules/libthorvg.so";
  void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!h) {
    g_libError = "lottie-react-native: libthorvg.so is not in this app (" + std::string(dlerror()) + ")";
    std::printf("[lottie] %s\n", g_libError.c_str());
    return false;
  }
  bool ok = true;
#define TVG_LOAD(name) ok &= (tvg.name = reinterpret_cast<decltype(tvg.name)>(dlsym(h, #name))) != nullptr;
  TVG_LOAD(tvg_engine_init)
  TVG_LOAD(tvg_swcanvas_create)
  TVG_LOAD(tvg_swcanvas_set_target)
  TVG_LOAD(tvg_canvas_add)
  TVG_LOAD(tvg_canvas_update)
  TVG_LOAD(tvg_canvas_draw)
  TVG_LOAD(tvg_canvas_sync)
  TVG_LOAD(tvg_canvas_destroy)
  TVG_LOAD(tvg_lottie_animation_new)
  TVG_LOAD(tvg_animation_get_picture)
  TVG_LOAD(tvg_animation_set_frame)
  TVG_LOAD(tvg_animation_get_total_frame)
  TVG_LOAD(tvg_animation_get_duration)
  TVG_LOAD(tvg_animation_del)
  TVG_LOAD(tvg_picture_load_data)
  TVG_LOAD(tvg_picture_get_size)
  TVG_LOAD(tvg_picture_set_size)
  TVG_LOAD(tvg_paint_translate)
#undef TVG_LOAD
  // two rendering threads besides the UI thread: TVs have 2-4 cores, the JS thread needs one
  if (!ok || tvg.tvg_engine_init(2) != TVG_RESULT_SUCCESS) {
    g_libError = "lottie-react-native: libthorvg.so is not the version this runtime needs";
    std::printf("[lottie] %s\n", g_libError.c_str());
    return false;
  }
  g_lib = Lib::Loaded;
  std::printf("[lottie] ThorVG loaded\n");
  return true;
}

void LottieRenderer::sync(const std::vector<Mounted>& mounted) {
  std::unordered_map<Tag, const Mounted*> seen;
  for (const auto& m : mounted) seen[m.tag] = &m;
  for (auto it = views_.begin(); it != views_.end();)
    it = seen.count(it->first) ? std::next(it) : views_.erase(it);
  for (const auto& m : mounted) {
    auto& slot = views_[m.tag];
    if (!slot) slot = std::make_unique<View>();
    View& v = *slot;
    const auto& p = *m.props;
    v.emitter = m.emitter;
    if (p.resizeMode != v.resizeMode) { v.resizeMode = p.resizeMode; v.layoutDirty = true; }
    if (p.speed != v.speed) {
      if (v.playing) { v.startFrame = v.frameNo; v.startedAt = now_; } // continue from here at the new speed
      v.speed = p.speed;
    }
    v.loop = p.loop;
    bool autoPlayOn = p.autoPlay && !v.autoPlay;
    v.autoPlay = p.autoPlay;
    std::string source = !p.sourceJson.empty() ? p.sourceJson
                         : !p.sourceURL.empty() ? "url:" + p.sourceURL
                         : !p.sourceName.empty() ? "name:" + p.sourceName
                         : !p.sourceDotLottieURI.empty() ? "dotlottie:" + p.sourceDotLottieURI : "";
    if (source != v.source) {
      v.source = source;
      load(v);
    } else if (autoPlayOn && v.loaded && !v.playing) {
      startPlay(v, -1, -1);
    }
    if (p.progress != v.progress) {
      v.progress = p.progress;
      if (v.loaded && !v.playing) v.frameNo = std::clamp(p.progress, 0.0f, 1.0f) * std::max(0.0f, v.total - 1);
    }
  }
}

void LottieRenderer::load(View& v) {
  v.loaded = false;
  v.playing = false;
  v.autoPlayed = false;
  v.loadId = ++nextLoadId_;
  if (v.source.empty()) return;
  if (!loadLibrary()) {
    if (v.emitter) v.emitter->onAnimationFailure(g_libError);
    return;
  }
  if (v.source.rfind("dotlottie:", 0) == 0) {
    finishLoad(v, "", "lottie-react-native on webOS: .lottie files are not supported, use the animation's .json");
    return;
  }
  if (v.source.rfind("url:", 0) != 0 && v.source.rfind("name:", 0) != 0) {
    finishLoad(v, v.source, "");
    return;
  }
  bool isName = v.source.rfind("name:", 0) == 0;
  std::string uri = v.source.substr(isName ? 5 : 4);
  if (uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0) {
    static auto client = getHttpClientFactory()();
    auto body = std::make_shared<std::string>();
    auto status = std::make_shared<uint16_t>(0);
    http::NetworkCallbacks cb;
    cb.onResponse = [status](uint16_t code, http::Headers) { *status = code; };
    cb.onBody = [body](std::unique_ptr<folly::IOBuf> buf) {
      for (auto& r : *buf) body->append(reinterpret_cast<const char*>(r.data()), r.size());
    };
    Tag tag = 0;
    for (auto& [t, view] : views_)
      if (view.get() == &v) tag = t;
    cb.onResponseComplete = [m = downloadsMutex_, out = downloads_, body, status, tag, id = v.loadId](std::string error, bool) {
      if (error.empty() && *status >= 400) error = "HTTP " + std::to_string(*status);
      std::lock_guard lock(*m);
      out->push_back({tag, id, std::move(*body), std::move(error)});
    };
    client->sendRequest(std::move(cb), "GET", uri, {}, {}, 30000, std::nullopt).release();
    return;
  }
  // a file: file://, an absolute path, or one in the app (sourceName: a bundled asset's name)
  std::string path = uri.rfind("file://", 0) == 0 ? uri.substr(7) : uri;
  if (!path.empty() && path[0] != '/') path = appDir_ + "/" + path;
  auto endsWith = [](const std::string& a, const char* b) { size_t n = std::strlen(b); return a.size() >= n && a.compare(a.size() - n, n, b) == 0; };
  if (isName && !endsWith(path, ".json")) path += ".json";
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    finishLoad(v, "", "cannot open " + path);
    return;
  }
  std::stringstream ss;
  ss << f.rdbuf();
  finishLoad(v, ss.str(), "");
}

void LottieRenderer::finishLoad(View& v, const std::string& json, const std::string& error) {
  if (v.canvas) { tvg.tvg_canvas_destroy(v.canvas); v.canvas = nullptr; }
  if (v.anim) { tvg.tvg_animation_del(v.anim); v.anim = nullptr; v.picture = nullptr; }
  std::string why = error;
  if (why.empty()) {
    v.anim = tvg.tvg_lottie_animation_new();
    v.picture = tvg.tvg_animation_get_picture(v.anim);
    if (tvg.tvg_picture_load_data(v.picture, json.data(), uint32_t(json.size()), "lottie+json", nullptr, true) != TVG_RESULT_SUCCESS)
      why = "not a Lottie animation ThorVG can read";
  }
  if (why.empty()) {
    float duration = 0;
    tvg.tvg_animation_get_total_frame(v.anim, &v.total);
    tvg.tvg_animation_get_duration(v.anim, &duration);
    tvg.tvg_picture_get_size(v.picture, &v.width, &v.height);
    v.fps = duration > 0 ? v.total / duration : 30;
    if (v.total < 1 || v.width <= 0 || v.height <= 0) why = "the animation is empty";
  }
  if (!why.empty()) {
    std::printf("[lottie] %s\n", why.c_str());
    if (v.anim) { tvg.tvg_animation_del(v.anim); v.anim = nullptr; v.picture = nullptr; }
    if (v.emitter) v.emitter->onAnimationFailure(why);
    return;
  }
  v.canvas = tvg.tvg_swcanvas_create(TVG_ENGINE_OPTION_DEFAULT);
  tvg.tvg_canvas_add(v.canvas, v.picture); // the canvas takes a reference; the animation keeps its own
  v.pw = v.ph = 0;
  v.layoutDirty = true;
  v.loaded = true;
  v.frameNo = std::clamp(v.progress, 0.0f, 1.0f) * (v.total - 1);
  v.drawnFrame = -1;
  if (v.emitter) v.emitter->onAnimationLoaded();
  if (v.autoPlay && !v.autoPlayed) {
    v.autoPlayed = true;
    startPlay(v, -1, -1);
  }
}

void LottieRenderer::startPlay(View& v, float from, float to) {
  float last = v.total - 1;
  if (from < 0 || to < 0) { from = 0; to = last; }
  if (from > to) std::swap(from, to); // play(end, start) plays the segment; speed sets the direction
  v.from = std::clamp(from, 0.0f, last);
  v.to = std::clamp(to, 0.0f, last);
  v.startFrame = v.speed < 0 ? v.to : v.from;
  v.frameNo = v.startFrame;
  v.startedAt = now_;
  v.playing = true;
}

void LottieRenderer::command(Tag tag, const std::string& name, const folly::dynamic& args) {
  auto it = views_.find(tag);
  if (it == views_.end()) return;
  View& v = *it->second;
  auto num = [&](size_t i) { return args.isArray() && args.size() > i && args[i].isNumber() ? float(args[i].asDouble()) : -1.0f; };
  if (name == "play") {
    if (v.loaded) startPlay(v, num(0), num(1));
  } else if (name == "pause") {
    v.playing = false;
  } else if (name == "resume") {
    if (v.loaded && !v.playing) {
      if (v.to <= v.from) { v.from = 0; v.to = v.total - 1; }
      v.startFrame = v.frameNo;
      v.startedAt = now_;
      v.playing = true;
    }
  } else if (name == "reset") {
    bool was = v.playing;
    v.playing = false;
    v.frameNo = 0;
    if (was && v.emitter) v.emitter->onAnimationFinish(true);
  } else {
    std::printf("[lottie] command %s: not supported\n", name.c_str());
  }
}

bool LottieRenderer::tick(double now) {
  now_ = now;
  std::vector<Download> done;
  {
    std::lock_guard lock(*downloadsMutex_);
    done.swap(*downloads_);
  }
  for (auto& d : done) {
    auto it = views_.find(d.tag);
    if (it != views_.end() && it->second->loadId == d.loadId) finishLoad(*it->second, d.body, d.error);
  }
  bool changed = !done.empty();
  for (auto& [tag, vp] : views_) {
    View& v = *vp;
    if (!v.playing) {
      changed |= v.loaded && v.frameNo != v.drawnFrame;
      continue;
    }
    float span = v.to - v.from;
    float f = v.startFrame + float((now - v.startedAt) * v.fps * v.speed);
    bool ended = v.speed >= 0 ? f > v.to : f < v.from;
    if (ended && v.loop && span > 0) {
      f = v.speed >= 0 ? v.from + std::fmod(f - v.from, span) : v.to - std::fmod(v.to - f, span);
    } else if (ended) {
      f = v.speed >= 0 ? v.to : v.from;
      v.playing = false;
      if (v.emitter) v.emitter->onAnimationFinish(false);
    }
    v.frameNo = f;
    changed |= f != v.drawnFrame;
  }
  return changed;
}

const LottieRenderer::Frame* LottieRenderer::frame(Tag tag, int width, int height) {
  auto it = views_.find(tag);
  if (it == views_.end() || !it->second->loaded || width <= 0 || height <= 0) return nullptr;
  View& v = *it->second;
  // render at the view's size in pixels, at most kMaxPixels (then drawn scaled up)
  int pw = width, ph = height;
  if (long(pw) * ph > kMaxPixels) {
    float k = std::sqrt(float(kMaxPixels) / (float(pw) * ph));
    pw = std::max(1, int(pw * k));
    ph = std::max(1, int(ph * k));
  }
  if (pw != v.pw || ph != v.ph) {
    v.pw = pw;
    v.ph = ph;
    v.pixels.assign(size_t(pw) * ph, 0);
    // ABGR8888 as 32-bit words is R, G, B, A in memory (little endian), premultiplied: GL_RGBA
    tvg.tvg_swcanvas_set_target(v.canvas, v.pixels.data(), uint32_t(pw), uint32_t(pw), uint32_t(ph), TVG_COLORSPACE_ABGR8888);
    v.layoutDirty = true;
  }
  if (v.layoutDirty) {
    float s;
    if (v.resizeMode == "cover") s = std::max(pw / v.width, ph / v.height);
    else if (v.resizeMode == "center") s = std::min(float(pw) / width, std::min(pw / v.width, ph / v.height)); // 1 unit a pixel at most
    else s = std::min(pw / v.width, ph / v.height); // contain
    tvg.tvg_picture_set_size(v.picture, v.width * s, v.height * s);
    tvg.tvg_paint_translate(v.picture, (pw - v.width * s) / 2, (ph - v.height * s) / 2);
  }
  if (v.layoutDirty || v.frameNo != v.drawnFrame) {
    tvg.tvg_animation_set_frame(v.anim, v.frameNo);
    tvg.tvg_canvas_update(v.canvas);
    tvg.tvg_canvas_draw(v.canvas, true);
    tvg.tvg_canvas_sync(v.canvas);
    if (!v.out.texture) {
      glGenTextures(1, &v.out.texture);
      glBindTexture(GL_TEXTURE_2D, v.out.texture);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    } else {
      glBindTexture(GL_TEXTURE_2D, v.out.texture);
    }
    if (v.texW != pw || v.texH != ph) {
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, pw, ph, 0, GL_RGBA, GL_UNSIGNED_BYTE, v.pixels.data());
      v.texW = pw;
      v.texH = ph;
    } else {
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pw, ph, GL_RGBA, GL_UNSIGNED_BYTE, v.pixels.data());
    }
    v.drawnFrame = v.frameNo;
    v.layoutDirty = false;
    v.out.version++;
  }
  v.out.dest[0] = 0;
  v.out.dest[1] = 0;
  v.out.dest[2] = float(width);
  v.out.dest[3] = float(height);
  return &v.out;
}

} // namespace rnwebos
