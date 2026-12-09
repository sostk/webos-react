#include "LottieRenderer.h"
#include "DotLottie.h"
#include "../components/lottie/LottieAnimationView.h"
#include <dlfcn.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include "LottieColorFilters.h"
#include "ThorVG.h"
#include <react/renderer/graphics/Color.h>
#include <react/http/IHttpClient.h>

using namespace facebook::react;

namespace rnwebos {

namespace {
const ThorVG* g_tvg = nullptr; // set by loadLibrary()
#define tvg (*g_tvg)
enum class Lib { Unknown, Loaded, Missing } g_lib = Lib::Unknown;
std::string g_libError;
// Largest frame rendered: a full-screen animation at 1080p (8 MB); bigger views are scaled up.
constexpr int kMaxPixels = 1920 * 1080;
} // namespace

struct LottieRenderer::View {
  std::string json;        // the animation as loaded (colorFilters are applied to a copy)
  std::vector<LottieColorFilterProp> colorFilters;
  std::shared_ptr<const LottieAnimationViewEventEmitter> emitter;
  std::string source;      // what is loaded (or loading): the JSON, or "url:..."/"name:..."
  std::string imageFolder; // imageAssetsFolder
  std::string fileDir;     // the folder of the file the animation came from, for its images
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
  std::string error;
  g_tvg = thorvg(appDir_, error);
  g_lib = g_tvg ? Lib::Loaded : Lib::Missing;
  if (!g_tvg) g_libError = "lottie-react-native: " + error;
  return g_tvg != nullptr;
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
    const bool filtersChanged = p.colorFilters != v.colorFilters;
    v.colorFilters = p.colorFilters;
    const bool folderChanged = p.imageAssetsFolder != v.imageFolder;
    v.imageFolder = p.imageAssetsFolder;
    if (source != v.source || (folderChanged && !source.empty())) {
      v.source = source;
      load(v);
    } else if (filtersChanged && v.loaded) {
      buildPicture(v); // the same frame and playback, in the new colours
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
  v.fileDir.clear();
  if (v.source.empty()) return;
  if (!loadLibrary()) {
    if (v.emitter) v.emitter->onAnimationFailure(g_libError);
    return;
  }
  const bool isDot = v.source.rfind("dotlottie:", 0) == 0; // a .lottie file: fetched as a URL is, unpacked in finishLoad
  if (!isDot && v.source.rfind("url:", 0) != 0 && v.source.rfind("name:", 0) != 0) {
    finishLoad(v, v.source, "");
    return;
  }
  bool isName = v.source.rfind("name:", 0) == 0;
  std::string uri = v.source.substr(isDot ? 10 : isName ? 5 : 4);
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
  v.fileDir = path.substr(0, path.rfind('/') + 1);
  std::ifstream f(path, std::ios::binary);
  if (!f) {
    finishLoad(v, "", "cannot open " + path);
    return;
  }
  std::stringstream ss;
  ss << f.rdbuf();
  finishLoad(v, ss.str(), "");
}

// v.json, with its colorFilters, as the animation ThorVG draws; "" or why it can't be.
std::string LottieRenderer::buildPicture(View& v) {
  if (v.canvas) { tvg.tvg_canvas_destroy(v.canvas); v.canvas = nullptr; }
  if (v.anim) { tvg.tvg_animation_del(v.anim); v.anim = nullptr; v.picture = nullptr; }
  std::vector<rnwebos::LottieColorFilter> filters;
  for (const auto& f : v.colorFilters) {
    if (f.keypath.empty() || !f.color) continue;
    auto c = colorComponentsFromColor(f.color);
    filters.push_back({f.keypath, c.red, c.green, c.blue, c.alpha});
  }
  const std::string json = applyLottieColorFilters(v.json, filters);
  v.anim = tvg.tvg_lottie_animation_new();
  v.picture = tvg.tvg_animation_get_picture(v.anim);
  if (tvg.tvg_picture_load_data(v.picture, json.data(), uint32_t(json.size()), "lottie+json", nullptr, true) != TVG_RESULT_SUCCESS) {
    tvg.tvg_animation_del(v.anim);
    v.anim = nullptr;
    v.picture = nullptr;
    return "not a Lottie animation ThorVG can read";
  }
  v.canvas = tvg.tvg_swcanvas_create(TVG_ENGINE_OPTION_DEFAULT);
  tvg.tvg_canvas_add(v.canvas, v.picture); // the canvas takes a reference; the animation keeps its own
  v.pw = v.ph = 0;
  v.layoutDirty = true;
  v.drawnFrame = -1;
  return "";
}

// Image assets that name files, put inline (ThorVG would look for them on its own, relative to
// nothing): imageAssetsFolder/<name> first (Android's way: a folder in the app), then <folder the
// animation came from>/<"u"><name> (iOS's), then the app's <"u"><name>. Not for animations from http(s).
std::string LottieRenderer::inlineImages(const View& v, const std::string& json, std::string* error) {
  std::string folder = v.imageFolder;
  if (folder.rfind("file://", 0) == 0) folder = folder.substr(7);
  if (!folder.empty() && folder[0] != '/') folder = appDir_ + "/" + folder;
  if (!folder.empty() && folder.back() != '/') folder += '/';
  const std::string fileDir = v.fileDir, appDir = appDir_ + "/";
  return inlineLottieImages(json, [&](const std::string& dir, const std::string& file, std::string* bytes) {
    for (const std::string& path : {folder.empty() ? std::string() : folder + file,
                                    fileDir.empty() ? std::string() : fileDir + dir + file, appDir + dir + file}) {
      if (path.empty()) continue;
      std::ifstream f(path, std::ios::binary);
      if (!f) continue;
      std::stringstream ss;
      ss << f.rdbuf();
      *bytes = ss.str();
      return true;
    }
    return false;
  }, error, !folder.empty());
}

void LottieRenderer::finishLoad(View& v, const std::string& json, const std::string& error) {
  std::string why = error;
  if (why.empty()) {
    v.json = v.source.rfind("dotlottie:", 0) == 0 ? dotLottieToJson(json, "", &why) : inlineImages(v, json, &why);
  }
  if (why.empty()) {
    why = buildPicture(v);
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
    if (v.canvas) { tvg.tvg_canvas_destroy(v.canvas); v.canvas = nullptr; }
    if (v.anim) { tvg.tvg_animation_del(v.anim); v.anim = nullptr; v.picture = nullptr; }
    if (v.emitter) v.emitter->onAnimationFailure(why);
    return;
  }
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
