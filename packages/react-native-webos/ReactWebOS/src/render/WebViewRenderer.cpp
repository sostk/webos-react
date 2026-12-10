#include "WebViewRenderer.h"
#include "../CurlApi.h"
#include "../components/webview/WebOSWebView.h"
#include "../platform/Idna.h"
#include "../text/FontManager.h"
#include "JpegDecoder.h"
#include <stb_image.h>
#include <folly/json.h>
#include <dlfcn.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace facebook::react;

namespace rnwebos {

namespace {
constexpr int kMaxImageSide = 2048; // as ImageCache: bigger images are scaled down when decoded
constexpr int kNavigationWaitMs = 1500; // onShouldStartLoadWithRequest: JS's answer, else the load goes on

// UTF-8 to code points (invalid bytes: U+FFFD)
uint32_t nextCodePoint(const unsigned char*& p, const unsigned char* end) {
  const unsigned char c = *p++;
  if (c < 0x80) return c;
  int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : -1;
  if (n < 0) return 0xFFFD;
  uint32_t cp = c & (0x3F >> n);
  for (int i = 0; i < n; ++i) {
    if (p >= end || (*p & 0xC0) != 0x80) return 0xFFFD;
    cp = (cp << 6) | (*p++ & 0x3F);
  }
  return cp;
}

// CSS's generic families have no file of their own: the TV's UI font
bool genericFamily(const std::string& f) {
  static const char* kGeneric[] = {"serif", "sans-serif", "monospace", "cursive", "fantasy", "system-ui", "ui-sans-serif",
                                   "ui-serif", "ui-monospace", "-apple-system", "blinkmacsystemfont", "emoji", "math"};
  std::string l = f;
  for (auto& c : l) c = char(std::tolower(static_cast<unsigned char>(c)));
  for (const char* g : kGeneric)
    if (l == g) return true;
  return false;
}

// The first family of a CSS font-family list, unquoted ("" for a generic one).
std::string firstFamily(const std::string& list) {
  std::string f = list.substr(0, list.find(','));
  auto trim = [](std::string s) {
    size_t b = s.find_first_not_of(" \t\"'"), e = s.find_last_not_of(" \t\"'");
    return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
  };
  f = trim(f);
  return genericFamily(f) ? std::string() : f;
}
} // namespace

// One mounted WebView and its page.
struct WebViewRenderer::View {
  WebViewRenderer* renderer = nullptr;
  Tag tag = -1;
  rnw_webview* page = nullptr;
  rnw_webview_host host{};
  std::shared_ptr<const WebOSWebViewEventEmitter> emitter;

  // what was applied
  std::string uri, headers, html, baseUrl, injected, injectedBefore;
  int sourceKey = -1;
  bool loaded = false;
  int cssWidth = 0, cssHeight = 0;
  std::atomic<bool> intercept{false};

  // what react-native-webview's events report
  std::string url, title;
  bool loading = false, canGoBack = false;

  // from the engine thread
  std::mutex mutex;
  std::vector<std::pair<std::string, std::string>> events;
  std::atomic<bool> dirty{true};
  std::condition_variable answered;
  std::map<int, bool> answers; // onShouldStartLoadWithRequest, by lock
  int nextLock = 1;
  bool closing = false;

  // the page's images as textures, by image id
  struct Texture {
    GLuint id = 0;
    uint64_t seen = 0;
  };
  std::unordered_map<uint64_t, Texture> textures;
  uint64_t paints = 0;
};

// ---- the engine's callbacks (engine and network threads)

static WebViewRenderer::View& viewOf(void* user) { return *static_cast<WebViewRenderer::View*>(user); }

static int hostFontOpen(void* user, const char* families, float size, int weight, int italic, float* ascent,
                        float* descent, float* height, float* xHeight) {
  return viewOf(user).renderer->openFont(families ? families : "", size, weight, italic != 0, ascent, descent, height,
                                         xHeight);
}

static float hostFontWidth(void* user, int handle, const char* utf8, size_t length) {
  auto& r = *viewOf(user).renderer;
  const auto f = r.font(handle);
  if (f.face < 0 || length == 0) return 0;
  // measured at the size it is drawn at, so text never comes out wider than it was laid out
  const float scale = r.cssScale(), px = f.size * scale;
  auto& fm = FontManager::shared();
  const auto* p = reinterpret_cast<const unsigned char*>(utf8);
  const auto* end = p + length;
  float width = 0;
  int prevFace = -1;
  uint32_t prevGlyph = 0;
  while (p < end) {
    const GlyphInfo g = fm.glyph(f.face, nextCodePoint(p, end), px);
    if (prevFace == g.face && g.face >= 0) width += fm.kerning(g.face, prevGlyph, g.glyph, px);
    width += g.advance;
    prevFace = g.face;
    prevGlyph = g.glyph;
  }
  return width / scale;
}

static int hostImageDecode(void*, const uint8_t* bytes, size_t length, int* width, int* height, uint8_t** rgba) {
  int w = 0, h = 0, n = 0;
  stbi_uc* px = stbi_load_from_memory(bytes, int(length), &w, &h, &n, 4);
  JpegImage jpeg; // stb_image can't decode some JPEGs: the TV's libjpeg can
  if (!px && length > 2 && bytes[0] == 0xFF && bytes[1] == 0xD8) {
    auto minSize = [](int sw, int sh, int& tw, int& th) {
      const double s = std::min(1.0, double(kMaxImageSide) / std::max(sw, sh));
      tw = std::max(1, int(sw * s));
      th = std::max(1, int(sh * s));
    };
    if (!decodeJpegWithSystemLib(bytes, length, minSize, jpeg)) return 0;
    w = jpeg.width;
    h = jpeg.height;
  }
  const uint8_t* src = px ? px : jpeg.rgba.data();
  if (!src || w <= 0 || h <= 0) return 0;
  // no bigger than a texture side: the area average of the source pixels under each one
  const double s = std::min(1.0, double(kMaxImageSide) / std::max(w, h));
  const int tw = std::max(1, int(w * s)), th = std::max(1, int(h * s));
  auto* out = static_cast<uint8_t*>(std::malloc(size_t(tw) * th * 4));
  if (!out) {
    if (px) stbi_image_free(px);
    return 0;
  }
  if (tw == w && th == h) {
    std::memcpy(out, src, size_t(w) * h * 4);
  } else {
    for (int y = 0; y < th; ++y) {
      const int y0 = int(int64_t(y) * h / th), y1 = std::max(y0 + 1, int(int64_t(y + 1) * h / th));
      for (int x = 0; x < tw; ++x) {
        const int x0 = int(int64_t(x) * w / tw), x1 = std::max(x0 + 1, int(int64_t(x + 1) * w / tw));
        uint32_t acc[4] = {0, 0, 0, 0};
        for (int sy = y0; sy < y1; ++sy)
          for (int sx = x0; sx < x1; ++sx)
            for (int c = 0; c < 4; ++c) acc[c] += src[(size_t(sy) * w + sx) * 4 + c];
        const uint32_t count = uint32_t(y1 - y0) * uint32_t(x1 - x0);
        for (int c = 0; c < 4; ++c) out[(size_t(y) * tw + x) * 4 + c] = uint8_t(acc[c] / count);
      }
    }
  }
  if (px) stbi_image_free(px);
  *width = tw;
  *height = th;
  *rgba = out;
  return 1;
}

static void hostInvalidate(void* user) { viewOf(user).dirty = true; }

static void hostEvent(void* user, const char* type, const char* json) {
  auto& v = viewOf(user);
  std::lock_guard lock(v.mutex);
  v.events.emplace_back(type, json ? json : "{}");
}

// onShouldStartLoadWithRequest: JS answers each navigation the page asks for, as on Android: the page
// waits a moment for the answer (shouldStartLoadWithRequestCallback), and goes on without one.
static int hostShouldNavigate(void* user, const char* url) {
  auto& v = viewOf(user);
  if (!v.intercept) return 1;
  std::unique_lock lock(v.mutex);
  if (v.closing) return 0;
  const int id = v.nextLock++;
  v.events.emplace_back("shouldStart", folly::toJson(folly::dynamic::object("url", url)("lockIdentifier", id)));
  v.dirty = true;
  const bool got = v.answered.wait_for(lock, std::chrono::milliseconds(kNavigationWaitMs),
                                       [&] { return v.closing || v.answers.count(id) != 0; });
  if (v.closing) return 0;
  if (!got) {
    std::fprintf(stderr, "[webview] no answer to onShouldStartLoadWithRequest for %s: loading it\n", url);
    return 1;
  }
  const bool allow = v.answers[id];
  v.answers.erase(id);
  return allow ? 1 : 0;
}

static int hostIdnaToAscii(void*, const char* utf8, size_t length, char* out, size_t outSize) {
  return idnaToAscii(utf8, length, out, outSize);
}

// One request with the TV's libcurl, as fetch() makes them (CurlApi: one handle per thread, kept for its
// next request: connections and TLS sessions are reused), but without the app's cookie jar and without
// following redirects: the page does both.
static long hostHttp(void*, const rnw_webview_request* r, char* error, size_t errorSize) {
  const CurlApi& api = CurlApi::get();
  if (!api.ok) {
    std::snprintf(error, errorSize, "libcurl is not available");
    return 0;
  }
  thread_local CURL* reused = nullptr;
  CURL* e = reused;
  if (e && api.easy_reset) api.easy_reset(e);
  else e = api.easy_init();
  if (!e) {
    std::snprintf(error, errorSize, "curl_easy_init failed");
    return 0;
  }
  curl_slist* headers = nullptr;
  for (const char* p = r->headers; p && *p;) {
    const char* end = std::strstr(p, "\r\n");
    std::string line = end ? std::string(p, end) : std::string(p);
    if (!line.empty()) headers = api.slist_append(headers, line.c_str());
    p = end ? end + 2 : p + line.size();
  }
  using Write = size_t (*)(char*, size_t, size_t, void*);
  Write onHeader = [](char* p, size_t s, size_t n, void* ud) -> size_t {
    auto* rq = static_cast<const rnw_webview_request*>(ud);
    rq->on_header(rq->context, p, s * n);
    return s * n;
  };
  Write onBody = [](char* p, size_t s, size_t n, void* ud) -> size_t {
    auto* rq = static_cast<const rnw_webview_request*>(ud);
    rq->on_body(rq->context, p, s * n);
    return s * n;
  };
  using Progress = int (*)(void*, curl_off_t, curl_off_t, curl_off_t, curl_off_t);
  Progress onProgress = [](void* ud, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
    auto* rq = static_cast<const rnw_webview_request*>(ud);
    return rq->cancelled && rq->cancelled(rq->context) ? 1 : 0;
  };
  api.easy_setopt(e, CURLOPT_URL, r->url);
  api.easy_setopt(e, CURLOPT_FOLLOWLOCATION, 0L);
  api.easy_setopt(e, CURLOPT_NOSIGNAL, 1L);
  api.easy_setopt(e, CURLOPT_ACCEPT_ENCODING, "");
  api.easy_setopt(e, CURLOPT_CONNECTTIMEOUT_MS, 10000L);
  api.easy_setopt(e, CURLOPT_TIMEOUT_MS, r->timeout_ms > 0 ? r->timeout_ms : 30000L);
  api.easy_setopt(e, CURLOPT_USERAGENT, r->user_agent && *r->user_agent ? r->user_agent : kUserAgent);
  api.easy_setopt(e, CURLOPT_HTTPHEADER, headers);
  api.easy_setopt(e, CURLOPT_HEADERFUNCTION, onHeader);
  api.easy_setopt(e, CURLOPT_HEADERDATA, r);
  api.easy_setopt(e, CURLOPT_WRITEFUNCTION, onBody);
  api.easy_setopt(e, CURLOPT_WRITEDATA, r);
  api.easy_setopt(e, CURLOPT_NOPROGRESS, 0L);
  api.easy_setopt(e, CURLOPT_XFERINFOFUNCTION, onProgress);
  api.easy_setopt(e, CURLOPT_XFERINFODATA, r);
  if (std::strcmp(r->method, "HEAD") == 0) {
    api.easy_setopt(e, CURLOPT_NOBODY, 1L);
  } else if (std::strcmp(r->method, "GET") != 0) {
    if (std::strcmp(r->method, "POST") != 0) api.easy_setopt(e, CURLOPT_CUSTOMREQUEST, r->method);
    api.easy_setopt(e, CURLOPT_POSTFIELDS, r->body ? r->body : "");
    api.easy_setopt(e, CURLOPT_POSTFIELDSIZE_LARGE, curl_off_t(r->body_length));
  }
  long status = 0;
  const CURLcode rc = api.easy_perform(e);
  if (rc == CURLE_OK) api.easy_getinfo(e, CURLINFO_RESPONSE_CODE, &status);
  else std::snprintf(error, errorSize, "%s", api.easy_strerror(rc));
  api.easy_setopt(e, CURLOPT_HTTPHEADER, static_cast<curl_slist*>(nullptr));
  api.slist_free_all(headers);
  if (api.easy_reset) reused = e;
  else api.easy_cleanup(e);
  return status;
}

// ---- fonts (engine threads)

int WebViewRenderer::openFont(const std::string& families, float size, int weight, bool italic, float* ascent,
                              float* descent, float* height, float* xHeight) {
  const std::string family = firstFamily(families);
  const int sizeKey = int(std::lround(size * 64));
  int handle;
  Font f;
  {
    std::lock_guard lock(fontMutex_);
    auto key = std::make_tuple(family, sizeKey, weight, italic);
    if (auto it = fontHandles_.find(key); it != fontHandles_.end()) {
      handle = it->second;
      f = fonts_[handle - 1];
    } else {
      f = {FontManager::shared().resolve({family, weight, italic}), size};
      fonts_.push_back(f);
      handle = int(fonts_.size());
      fontHandles_[key] = handle;
    }
  }
  const float scale = cssScale();
  const FontMetrics m = FontManager::shared().metrics(f.face, size * scale);
  *ascent = m.ascender / scale;
  *descent = m.descender / scale;
  *height = m.lineHeight / scale;
  *xHeight = size * 0.5f;
  return handle;
}

WebViewRenderer::Font WebViewRenderer::font(int handle) {
  std::lock_guard lock(fontMutex_);
  if (handle < 1 || handle > int(fonts_.size())) return {-1, 0};
  return fonts_[handle - 1];
}

// ---- the views (UI thread)

WebViewRenderer::WebViewRenderer() = default;

WebViewRenderer::~WebViewRenderer() {
  for (auto& [tag, v] : views_) close(*v);
}

bool WebViewRenderer::loadLibrary() {
  if (loadTried_) return api_ != nullptr;
  loadTried_ = true;
  const std::string path = appDir_ + "/lib/modules/liblightwebview.so";
  library_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!library_) {
    std::fprintf(stderr, "[webview] no web engine: %s (add @react-native-webos/webview to the app)\n", dlerror());
    return false;
  }
  using Engine = const rnw_webview_api* (*)();
  auto engine = reinterpret_cast<Engine>(dlsym(library_, "rnw_webview_engine"));
  const rnw_webview_api* api = engine ? engine() : nullptr;
  if (!api || api->abi != RNW_WEBVIEW_ABI) {
    std::fprintf(stderr, "[webview] %s: web engine ABI %u, this runtime's is %u: use a matching @react-native-webos/webview\n",
                 path.c_str(), api ? api->abi : 0, RNW_WEBVIEW_ABI);
    return false;
  }
  api_ = api;
  std::printf("[webview] web engine loaded\n");
  return true;
}

void WebViewRenderer::close(View& v) {
  if (!v.page) return;
  {
    std::lock_guard lock(v.mutex);
    v.closing = true; // a page waiting for onShouldStartLoadWithRequest stops waiting
  }
  v.answered.notify_all();
  api_->destroy(v.page);
  v.page = nullptr;
  for (auto& [id, t] : v.textures) glDeleteTextures(1, &t.id);
  v.textures.clear();
}

void WebViewRenderer::sync(const std::vector<Mounted>& views) {
  std::unordered_map<Tag, const Mounted*> mounted;
  for (const auto& m : views) mounted[m.tag] = &m;
  for (auto it = views_.begin(); it != views_.end();) {
    if (mounted.count(it->first)) {
      ++it;
      continue;
    }
    close(*it->second);
    it = views_.erase(it);
  }
  for (const auto& m : views) {
    auto& slot = views_[m.tag];
    if (!slot) {
      slot = std::make_unique<View>();
      slot->renderer = this;
      slot->tag = m.tag;
    }
    slot->emitter = m.emitter;
    if (m.props) apply(*slot, *m.props, m.width, m.height);
  }
}

void WebViewRenderer::apply(View& v, const WebOSWebViewProps& p, float width, float height) {
  const int cssW = int(std::lround(width / kPointsPerCssPixel)), cssH = int(std::lround(height / kPointsPerCssPixel));
  v.intercept = p.interceptNavigation;
  if (!v.page) {
    if (cssW <= 0 || cssH <= 0 || !loadLibrary()) return;
    v.host = {&v, hostFontOpen, hostFontWidth, hostImageDecode, hostInvalidate, hostEvent, hostShouldNavigate,
              hostIdnaToAscii, hostHttp};
    // cookies and localStorage kept in the app's data folder (none in incognito)
    std::string dataDir;
    if (!p.incognito)
      if (const char* d = std::getenv("RNW_DATA_DIR"); d && *d) dataDir = std::string(d) + "/webview";
    rnw_webview_config config{p.userAgent.c_str(), dataDir.c_str(), cssW, cssH, p.cookiesEnabled ? 1 : 0,
                              p.domStorageEnabled ? 1 : 0, nullptr};
    v.page = api_->create(&v.host, &config);
    if (!v.page) {
      std::fprintf(stderr, "[webview] %d: the engine could not start a page\n", v.tag);
      return;
    }
    v.cssWidth = cssW;
    v.cssHeight = cssH;
  }
  if (cssW > 0 && cssH > 0 && (cssW != v.cssWidth || cssH != v.cssHeight)) {
    api_->set_viewport(v.page, cssW, cssH);
    v.cssWidth = cssW;
    v.cssHeight = cssH;
  }
  if (p.injectedJavaScriptBeforeContentLoaded != v.injectedBefore) {
    v.injectedBefore = p.injectedJavaScriptBeforeContentLoaded;
    api_->set_injected(v.page, v.injectedBefore.c_str(), 1);
  }
  if (p.injectedJavaScript != v.injected) {
    v.injected = p.injectedJavaScript;
    api_->set_injected(v.page, v.injected.c_str(), 0);
  }
  const bool source = !v.loaded || p.sourceUri != v.uri || p.sourceHeaders != v.headers || p.sourceHtml != v.html ||
                      p.baseUrl != v.baseUrl || p.sourceKey != v.sourceKey;
  if (source) {
    v.uri = p.sourceUri;
    v.headers = p.sourceHeaders;
    v.html = p.sourceHtml;
    v.baseUrl = p.baseUrl;
    v.sourceKey = p.sourceKey;
    if (!v.html.empty()) {
      api_->load_html(v.page, v.html.c_str(), v.baseUrl.c_str());
      v.loaded = true;
    } else if (!v.uri.empty()) {
      api_->load_url(v.page, v.uri.c_str(), v.headers.c_str());
      v.loaded = true;
    }
  }
}

void WebViewRenderer::command(Tag tag, const std::string& name, const folly::dynamic& args) {
  auto it = views_.find(tag);
  if (it == views_.end() || !it->second->page) return;
  View& v = *it->second;
  auto arg = [&](size_t i) { return args.isArray() && args.size() > i && args[i].isString() ? args[i].asString() : std::string(); };
  if (name == "goBack") api_->go_back(v.page);
  else if (name == "reload") api_->reload(v.page);
  else if (name == "stopLoading") api_->stop(v.page);
  else if (name == "postMessage") api_->post_message(v.page, arg(0).c_str());
  else if (name == "injectJavaScript") api_->evaluate(v.page, arg(0).c_str(), 0);
  else if (name == "loadUrl") api_->load_url(v.page, arg(0).c_str(), nullptr);
  else if (name == "shouldStartLoadWithRequestCallback") {
    if (!args.isArray() || args.size() < 2) return;
    {
      std::lock_guard lock(v.mutex);
      v.answers[int(args[1].asInt())] = args[0].asBool();
    }
    v.answered.notify_all();
  } else if (name != "goForward" && name != "clearHistory" && name != "clearCache" && name != "clearFormData") {
    std::printf("[webview] command %s (unsupported)\n", name.c_str());
  }
}

folly::dynamic WebViewRenderer::navState(const View& v) const {
  return folly::dynamic::object("url", v.url)("title", v.title)("loading", v.loading)("canGoBack", v.canGoBack)(
      "canGoForward", false)("lockIdentifier", 0)("navigationType", "other")("mainDocumentURL", v.url)("target", v.tag);
}

void WebViewRenderer::emit(View& v, const std::string& type, folly::dynamic payload) {
  if (v.emitter) v.emitter->onWebEvent(type, std::move(payload));
}

// An engine event, as react-native-webview's.
void WebViewRenderer::deliver(View& v, const std::string& type, const std::string& json) {
  folly::dynamic d;
  try {
    d = folly::parseJson(json);
  } catch (...) {
    return;
  }
  auto str = [&](const char* k) { return d.isObject() && d.get_ptr(k) && d[k].isString() ? d[k].asString() : std::string(); };
  if (type == "loadStart") {
    v.url = str("url");
    v.loading = true;
    emit(v, "loadingStart", navState(v));
    emit(v, "navigationStateChange", navState(v));
  } else if (type == "loadEnd") {
    v.url = str("url").empty() ? v.url : str("url");
    v.loading = false;
    const std::string error = str("error");
    if (error.empty()) {
      auto progress = navState(v);
      progress["progress"] = 1.0;
      emit(v, "loadingProgress", std::move(progress));
      emit(v, "loadingFinish", navState(v));
    } else {
      auto e = navState(v);
      e["code"] = -1;
      e["description"] = error;
      e["domain"] = "lightwebview";
      emit(v, "loadingError", std::move(e));
    }
    emit(v, "navigationStateChange", navState(v));
  } else if (type == "urlChange") {
    v.url = str("url");
    emit(v, "navigationStateChange", navState(v));
  } else if (type == "title") {
    v.title = str("title");
    emit(v, "navigationStateChange", navState(v));
  } else if (type == "history") {
    v.canGoBack = d.isObject() && d.get_ptr("canGoBack") && d["canGoBack"].asBool();
    emit(v, "navigationStateChange", navState(v));
  } else if (type == "message") {
    auto m = navState(v);
    m["data"] = str("data");
    emit(v, "message", std::move(m));
  } else if (type == "shouldStart") {
    auto s = navState(v);
    s["url"] = str("url");
    s["lockIdentifier"] = d.isObject() && d.get_ptr("lockIdentifier") ? d["lockIdentifier"] : folly::dynamic(0);
    s["isTopFrame"] = true;
    emit(v, "shouldStartLoadWithRequest", std::move(s));
  } else if (type == "console") {
    std::printf("[webview] console.%s: %s\n", str("level").c_str(), str("text").c_str());
  }
}

bool WebViewRenderer::tick() {
  bool draw = false;
  for (auto& [tag, v] : views_) {
    std::vector<std::pair<std::string, std::string>> events;
    {
      std::lock_guard lock(v->mutex);
      events.swap(v->events);
    }
    for (const auto& [type, json] : events) deliver(*v, type, json);
    if (v->dirty.exchange(false)) draw = true;
  }
  return draw;
}

// ---- drawing

void WebViewRenderer::paint(Tag tag, GLPainter& painter, const Mat4& model, float w, float h, float opacity,
                            bool focused, const std::function<void(float, float, float, float)>& clip,
                            const std::function<void()>& unclip) {
  auto it = views_.find(tag);
  if (it == views_.end() || !it->second->page) return;
  View& v = *it->second;
  const rnw_webview_frame* frame = api_->acquire(v.page);
  if (!frame) return;
  const float s = v.cssWidth > 0 ? w / float(v.cssWidth) : cssScale(); // pixels per CSS pixel
  const float sx = frame->scroll_x, sy = frame->scroll_y;
  const float ox = model[12], oy = model[13];
  auto rgba = [](const rnw_webview_op& op) { return RGBA{op.r / 255.0f, op.g / 255.0f, op.b / 255.0f, op.a / 255.0f}; };
  const uint64_t paint = ++v.paints;

  clip(ox, oy, w, h);
  BoxStyle background;
  background.width = w;
  background.height = h;
  background.fill = {frame->background[0] / 255.0f, frame->background[1] / 255.0f, frame->background[2] / 255.0f,
                     frame->background[3] / 255.0f};
  background.opacity = opacity;
  painter.drawBox(model, background);

  auto& fm = FontManager::shared();
  std::vector<GLPainter::GlyphQuad> quads;
  for (size_t i = 0; i < frame->count; ++i) {
    const rnw_webview_op& op = frame->ops[i];
    const float x = (op.box.x - sx) * s, y = (op.box.y - sy) * s, bw = op.box.w * s, bh = op.box.h * s;
    // images stay as textures while the page shows them, on screen or not
    if (op.kind == RNW_WEBVIEW_IMAGE) {
      auto t = v.textures.find(op.image_id);
      if (t != v.textures.end()) t->second.seen = paint;
    }
    // off screen (text: box.y is the baseline, the box a line around it)
    const float top = op.kind == RNW_WEBVIEW_TEXT ? y - op.box.h * s * 2 : y;
    const float bottom = op.kind == RNW_WEBVIEW_TEXT ? y + op.box.h * s : y + bh;
    if (bottom < 0 || top > h || (op.kind != RNW_WEBVIEW_TEXT && (x + bw < 0 || x > w))) continue;
    if (op.clipped) clip(ox + (op.clip.x - sx) * s, oy + (op.clip.y - sy) * s, op.clip.w * s, op.clip.h * s);
    const float radii[4] = {op.radius * s, op.radius * s, op.radius * s, op.radius * s};
    switch (op.kind) {
      case RNW_WEBVIEW_FILL:
      case RNW_WEBVIEW_BORDER: {
        BoxStyle b;
        b.width = bw;
        b.height = bh;
        std::copy(radii, radii + 4, b.radii);
        b.opacity = opacity;
        if (op.kind == RNW_WEBVIEW_FILL) {
          b.fill = rgba(op);
        } else {
          b.border = rgba(op);
          std::fill(b.borderWidths, b.borderWidths + 4, std::max(1.0f, op.width * s));
        }
        painter.drawBox(mat4Mul(model, mat4Translate(x, y)), b);
        break;
      }
      case RNW_WEBVIEW_TEXT: {
        const Font f = font(op.font);
        if (f.face < 0) break;
        const float px = f.size * s;
        const auto* p = reinterpret_cast<const unsigned char*>(op.text);
        const auto* end = p + op.text_length;
        float pen = x;
        int prevFace = -1;
        uint32_t prevGlyph = 0;
        quads.clear();
        while (p < end) {
          const uint32_t cp = nextCodePoint(p, end);
          const GlyphInfo g = fm.glyph(f.face, cp, px);
          if (prevFace == g.face && g.face >= 0) pen += fm.kerning(g.face, prevGlyph, g.glyph, px);
          if (cp > 0x20 && g.face >= 0) quads.push_back({g.face, g.glyph, px, pen, y, rgba(op)});
          pen += g.advance;
          prevFace = g.face;
          prevGlyph = g.glyph;
        }
        if (!quads.empty()) painter.drawGlyphs(model, quads, opacity);
        break;
      }
      case RNW_WEBVIEW_IMAGE: {
        if (!op.rgba || op.image_width <= 0 || op.image_height <= 0) break;
        auto& t = v.textures[op.image_id];
        if (!t.id) {
          // premultiplied, as the painter blends
          std::vector<uint8_t> px(op.rgba, op.rgba + size_t(op.image_width) * op.image_height * 4);
          for (size_t k = 0; k < px.size(); k += 4) {
            const unsigned a = px[k + 3];
            px[k] = uint8_t(px[k] * a / 255);
            px[k + 1] = uint8_t(px[k + 1] * a / 255);
            px[k + 2] = uint8_t(px[k + 2] * a / 255);
          }
          glGenTextures(1, &t.id);
          glBindTexture(GL_TEXTURE_2D, t.id);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
          glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
          glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, op.image_width, op.image_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        }
        t.seen = paint;
        const float dest[4] = {0, 0, bw, bh};
        painter.drawImage(mat4Mul(model, mat4Translate(x, y)), bw, bh, radii, t.id, dest, opacity, op.image_id);
        break;
      }
      case RNW_WEBVIEW_VIDEO: { // video in pages comes later: a black box where it would show
        BoxStyle b;
        b.width = bw;
        b.height = bh;
        b.fill = {0, 0, 0, 1};
        b.opacity = opacity;
        painter.drawBox(mat4Mul(model, mat4Translate(x, y)), b);
        break;
      }
      default:
        break;
    }
    if (op.clipped) unclip();
  }

  // the element the remote is on
  if (focused && frame->has_focus) {
    const float pad = 3 * s;
    BoxStyle ring;
    ring.width = frame->focus.w * s + 2 * pad;
    ring.height = frame->focus.h * s + 2 * pad;
    ring.border = {0.11f, 0.45f, 0.91f, 1};
    std::fill(ring.borderWidths, ring.borderWidths + 4, 3 * s);
    std::fill(ring.radii, ring.radii + 4, 4 * s);
    ring.opacity = opacity;
    painter.drawBox(mat4Mul(model, mat4Translate(frame->focus.x * s - pad, frame->focus.y * s - pad)), ring);
  }
  unclip();
  api_->release(v.page, frame);

  // textures of images the page no longer shows
  for (auto t = v.textures.begin(); t != v.textures.end();) {
    if (t->second.seen == paint) {
      ++t;
      continue;
    }
    glDeleteTextures(1, &t->second.id);
    t = v.textures.erase(t);
  }
}

// ---- input

bool WebViewRenderer::arrow(Tag tag, int direction) {
  auto it = views_.find(tag);
  if (it == views_.end() || !it->second->page) return false;
  if (!api_->arrow(it->second->page, direction)) return false;
  it->second->dirty = true;
  return true;
}

void WebViewRenderer::enter(Tag tag, int direction) {
  auto it = views_.find(tag);
  if (it == views_.end() || !it->second->page) return;
  if (api_->enter(it->second->page, direction)) it->second->dirty = true;
}

int WebViewRenderer::activate(Tag tag) {
  auto it = views_.find(tag);
  if (it == views_.end() || !it->second->page) return 0;
  auto* page = it->second->page;
  const rnw_webview_frame* f = api_->acquire(page);
  const bool focused = f && f->has_focus;
  if (f) api_->release(page, f);
  if (!focused) return 0;
  return api_->activate(page) ? 2 : 1;
}

void WebViewRenderer::typeText(Tag tag, const std::string& utf8) {
  if (auto it = views_.find(tag); it != views_.end() && it->second->page) api_->type_text(it->second->page, utf8.c_str());
}

void WebViewRenderer::editKey(Tag tag, const char* key) {
  if (auto it = views_.find(tag); it != views_.end() && it->second->page) api_->edit_key(it->second->page, key);
}

void WebViewRenderer::click(Tag tag, float x, float y) {
  if (auto it = views_.find(tag); it != views_.end() && it->second->page)
    api_->click(it->second->page, x / kPointsPerCssPixel, y / kPointsPerCssPixel);
}

void WebViewRenderer::scroll(Tag tag, float dx, float dy) {
  if (auto it = views_.find(tag); it != views_.end() && it->second->page)
    api_->scroll_by(it->second->page, dx / kPointsPerCssPixel, dy / kPointsPerCssPixel);
}

void WebViewRenderer::hover(Tag tag, float x, float y) {
  if (auto it = views_.find(tag); it != views_.end() && it->second->page)
    api_->hover(it->second->page, x / kPointsPerCssPixel, y / kPointsPerCssPixel);
}

} // namespace rnwebos
