#include "WebViewRenderer.h"
#include "../CurlApi.h"
#include "../components/webview/WebOSWebView.h"
#include "../modules/LunaServiceModule.h"
#include "../modules/MediaPlayerModule.h"
#include "../modules/WebOSModules.h"
#include "../platform/HttpsBridge.h"
#include "../platform/Idna.h"
#include "../platform/VideoPlane.h"
#include <react-native-webos/MediaSourcePlayer.h>
#include "../text/FontManager.h"
#include "JpegDecoder.h"
#include <stb_image.h>
#include <folly/json.h>
#include <dlfcn.h>
#include <algorithm>
#include <atomic>
#include <chrono>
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
struct WebViewRenderer::MediaCommand {
  int command, id;
  std::string url, headers;
  bool video, autoplay, muted;
  double seconds, volume, rate;
  int buffer = 0;          // MediaSource
  bool init = false, ended = false;
  double end = 0;
  std::string bytes;
};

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

  // The page's media players (host->media): its commands, from the engine thread, run in tick()
  std::vector<WebViewRenderer::MediaCommand> mediaCommands; // under mutex
  std::map<int, std::unique_ptr<WebViewRenderer::Player>> players; // by the page's player id
};

// One of a page's <video> or <audio>: an NDL player (the TV's, as <Video> uses), started when the page
// plays it (a page may hold many it never plays; the TV has five players, one before webOS 5), in an
// exported video window placed over the element. UI thread, except the inbox.
struct WebViewRenderer::Player {
  struct Inbox { // NDL's events, from its thread
    std::mutex mutex;
    std::vector<std::string> events;
  };
  int id = 0;
  bool video = true;
  std::string url, headers;
  int slot = -1;
  std::string windowId, mediaId;
  std::shared_ptr<Inbox> inbox = std::make_shared<Inbox>();
  rnw_msp* msp = nullptr; // a MediaSource: played by the direct player instead of NDL
  double reportedAt = -1; // (a MediaSource's) position last reported
  bool started = false, loaded = false, settled = false;
  bool wantPlay = false;
  double startAt = -1; // a seek before it had loaded
  double volume = 1;
  bool muted = false, volumeSet = false;
  double rate = 1;
  // what the page is told
  int phase = RNW_WEBVIEW_MEDIA_OPENING;
  double position = 0, duration = NAN;
  int width = 0, height = 0;
  bool buffering = false, seeking = false;
  std::string error;
  // where its window was placed (UI pixels), and the re-placements webOS 6 needs
  int placed[10] = {}; // box x, y, w, h; clip x0, y0, x1, y1; the picture's width, height
  std::vector<double> replaceAt;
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

static void hostMedia(void* user, const rnw_webview_media* m) {
  auto& v = viewOf(user);
  WebViewRenderer::MediaCommand c{m->command, m->id, m->url ? m->url : "", m->headers ? m->headers : "", m->video != 0,
                                  m->autoplay != 0, m->muted != 0, m->seconds, m->volume, m->rate};
  c.buffer = m->buffer;
  c.init = m->init != 0;
  c.ended = m->ended != 0;
  c.end = m->end;
  if (m->command == RNW_WEBVIEW_MEDIA_MSE_APPEND && m->bytes) c.bytes.assign(reinterpret_cast<const char*>(m->bytes), m->length);
  std::lock_guard lock(v.mutex);
  v.mediaCommands.push_back(std::move(c));
  v.dirty = true;
}

static int hostMseSupported(void* user, const char* mime) {
  const rnw_msp_api* api = viewOf(user).renderer->mediaSource();
  return api && mime && api->supported(mime) ? 1 : 0;
}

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
  if (status >= 400 || rc != CURLE_OK) { // what a page failed to load, in the log (not its query: tokens)
    const std::string url = r->url;
    std::fprintf(stderr, "[webview] %s %s: %s\n", r->method, url.substr(0, url.find('?')).c_str(),
                 rc == CURLE_OK ? std::to_string(status).c_str() : error);
  }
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
  for (auto& [id, pl] : v.players) stopPlayer(*pl);
  v.players.clear();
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
              hostIdnaToAscii, hostHttp, hostMedia, hostMseSupported};
    // cookies and localStorage kept in the app's data folder (none in incognito)
    std::string dataDir;
    if (!p.incognito)
      if (const char* d = std::getenv("RNW_DATA_DIR"); d && *d) dataDir = std::string(d) + "/webview";
    rnw_webview_config config{p.userAgent.c_str(), dataDir.c_str(), cssW, cssH, p.cookiesEnabled ? 1 : 0,
                              p.domStorageEnabled ? 1 : 0, p.blockedUrls.empty() ? nullptr : p.blockedUrls.c_str()};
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
  const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  bool playing = false;
  for (auto& [tag, v] : views_) {
    std::vector<std::pair<std::string, std::string>> events;
    std::vector<MediaCommand> commands;
    {
      std::lock_guard lock(v->mutex);
      events.swap(v->events);
      commands.swap(v->mediaCommands);
    }
    for (const auto& [type, json] : events) deliver(*v, type, json);
    for (const auto& c : commands) mediaCommand(*v, c);
    for (auto& [id, pl] : v->players) {
      if (pl->msp ? mediaSourceState(*v, *pl) : mediaEvents(*v, *pl)) draw = true;
      for (auto it = pl->replaceAt.begin(); it != pl->replaceAt.end();) {
        if (now < *it) { ++it; continue; }
        placeWindow(*pl);
        it = pl->replaceAt.erase(it);
      }
      playing = playing || (pl->video && pl->phase == RNW_WEBVIEW_MEDIA_PLAYING);
    }
    if (v->dirty.exchange(false)) draw = true;
  }
  // players left while loading: freed once they have loaded or failed (NDL refuses to unload before)
  for (auto it = dropped_.begin(); it != dropped_.end();) {
    bool done = now > it->deadline;
    {
      auto* inbox = static_cast<Player::Inbox*>(it->inbox.get());
      std::lock_guard lock(inbox->mutex);
      for (const auto& e : inbox->events)
        done = done || e.find("loadCompleted") != std::string::npos || e.find("\"error\"") != std::string::npos ||
               e.find("unloadCompleted") != std::string::npos;
      inbox->events.clear();
    }
    if (!done) { ++it; continue; }
    NativeMedia::unload(it->slot);
    NativeMedia::release(it->slot);
    VideoPlane::releaseWindow(it->windowId);
    it = dropped_.erase(it);
  }
  keepAwake(playing, now);
  return draw;
}

// ---- media in pages

void WebViewRenderer::mediaCommand(View& v, const MediaCommand& c) {
  auto it = v.players.find(c.id);
  Player* pl = it != v.players.end() ? it->second.get() : nullptr;
  switch (c.command) {
    case RNW_WEBVIEW_MEDIA_LOAD: {
      if (pl) stopPlayer(*pl);
      auto fresh = std::make_unique<Player>();
      fresh->id = c.id;
      fresh->video = c.video;
      fresh->url = c.url;
      fresh->headers = c.headers;
      if (pl) { // the page's volume and rate stay
        fresh->volume = pl->volume;
        fresh->muted = pl->muted;
        fresh->volumeSet = pl->volumeSet;
        fresh->rate = pl->rate;
      }
      pl = fresh.get();
      v.players[c.id] = std::move(fresh);
      if (c.autoplay) {
        pl->wantPlay = true;
        startPlayer(v, *pl);
      }
      break;
    }
    case RNW_WEBVIEW_MEDIA_MSE_OPEN: {
      if (pl) stopPlayer(*pl);
      auto fresh = std::make_unique<Player>();
      fresh->id = c.id;
      fresh->video = c.video;
      fresh->started = true;
      fresh->wantPlay = c.autoplay;
      if (pl) {
        fresh->volume = pl->volume;
        fresh->muted = pl->muted;
        fresh->rate = pl->rate;
      }
      pl = fresh.get();
      v.players[c.id] = std::move(fresh);
      const rnw_msp_api* api = mediaSource();
      if (api) {
        if (pl->video) pl->windowId = VideoPlane::createWindow();
        pl->msp = api->create(pl->windowId.c_str());
      }
      if (!pl->msp) {
        VideoPlane::releaseWindow(pl->windowId);
        pl->windowId.clear();
        pl->phase = RNW_WEBVIEW_MEDIA_ERROR;
        pl->error = "MediaSource needs @react-native-webos/direct-player";
        report(v, *pl);
        break;
      }
      std::printf("[webview] media %d: MediaSource (%s)\n", pl->id, pl->video ? "video" : "audio");
      if (pl->rate != 1) api->set_speed(pl->msp, pl->rate);
      if (pl->wantPlay) api->play(pl->msp);
      break;
    }
    case RNW_WEBVIEW_MEDIA_MSE_BUFFER:
      if (pl && pl->msp) mediaSource()->add_buffer(pl->msp, c.url.c_str());
      break;
    case RNW_WEBVIEW_MEDIA_MSE_APPEND:
      if (pl && pl->msp)
        mediaSource()->append(pl->msp, c.buffer, c.init ? 1 : 0, c.seconds, c.end,
                              reinterpret_cast<const uint8_t*>(c.bytes.data()), c.bytes.size());
      break;
    case RNW_WEBVIEW_MEDIA_MSE_REMOVE:
      if (pl && pl->msp) mediaSource()->remove(pl->msp, c.buffer, c.seconds, c.end);
      break;
    case RNW_WEBVIEW_MEDIA_MSE_DURATION:
      if (pl && pl->msp) {
        mediaSource()->set_duration(pl->msp, c.seconds);
        pl->duration = c.seconds;
      }
      break;
    case RNW_WEBVIEW_MEDIA_MSE_END:
      if (pl && pl->msp) mediaSource()->end_of_stream(pl->msp, c.ended ? 1 : 0);
      break;
    case RNW_WEBVIEW_MEDIA_PLAY:
      if (!pl) break;
      pl->wantPlay = true;
      if (pl->msp) mediaSource()->play(pl->msp);
      else if (!pl->started) startPlayer(v, *pl);
      else if (pl->loaded && NativeMedia::play(pl->slot)) {
        pl->phase = RNW_WEBVIEW_MEDIA_PLAYING;
        report(v, *pl);
      }
      break;
    case RNW_WEBVIEW_MEDIA_PAUSE:
      if (!pl) break;
      pl->wantPlay = false;
      if (pl->msp) mediaSource()->pause(pl->msp);
      else if (pl->loaded && NativeMedia::pause(pl->slot)) {
        pl->phase = RNW_WEBVIEW_MEDIA_PAUSED;
        report(v, *pl);
      }
      break;
    case RNW_WEBVIEW_MEDIA_SEEK:
      if (!pl) break;
      if (pl->msp) {
        mediaSource()->seek(pl->msp, c.seconds);
        pl->position = c.seconds;
        break;
      }
      if (!pl->loaded) {
        pl->startAt = c.seconds;
        break;
      }
      if (NativeMedia::seek(pl->slot, (long long)std::llround(c.seconds * 1000))) {
        pl->seeking = true;
        pl->position = c.seconds;
        report(v, *pl);
      }
      break;
    case RNW_WEBVIEW_MEDIA_VOLUME:
      if (!pl) break;
      pl->volume = c.volume;
      pl->muted = c.muted;
      pl->volumeSet = true;
      applyVolume(*pl);
      break;
    case RNW_WEBVIEW_MEDIA_RATE:
      if (!pl) break;
      pl->rate = c.rate;
      if (pl->msp) mediaSource()->set_speed(pl->msp, c.rate);
      else applyRate(*pl);
      break;
    case RNW_WEBVIEW_MEDIA_UNLOAD:
      if (!pl) break;
      stopPlayer(*pl);
      v.players.erase(c.id);
      break;
  }
}

// As Video.js: a transport type for streams only
static const char* transportType(const std::string& url) {
  std::string lower(url);
  for (char& ch : lower) ch = char(std::tolower((unsigned char)ch));
  if (lower.rfind("udp://", 0) == 0) return "UDP";
  if (lower.rfind("rtp://", 0) == 0) return "RTP";
  if (lower.rfind("rtsp://", 0) == 0) return "RTSP";
  const std::string path = lower.substr(0, lower.find_first_of("?#"));
  if ((path.size() > 4 && path.compare(path.size() - 4, 4, ".mpd") == 0) || lower.find("format=mpd") != std::string::npos)
    return "MPEG-DASH";
  if (lower.find("m3u8") != std::string::npos) return "HLS";
  if (lower.find(".ism/manifest") != std::string::npos || lower.find(".isml/manifest") != std::string::npos) return "MSIIS";
  return nullptr;
}

void WebViewRenderer::startPlayer(View& v, Player& pl) {
  pl.started = true;
  auto fail = [&](const std::string& why) {
    std::fprintf(stderr, "[webview] media %d: %s\n", pl.id, why.c_str());
    pl.phase = RNW_WEBVIEW_MEDIA_ERROR;
    pl.error = why;
    report(v, pl);
  };
  if (pl.video) pl.windowId = VideoPlane::createWindow(); // "" without exported windows: NDL places it
  std::weak_ptr<Player::Inbox> inbox = pl.inbox;
  pl.slot = NativeMedia::create(pl.windowId, [inbox](const char* json) {
    if (auto in = inbox.lock()) {
      std::lock_guard lock(in->mutex);
      in->events.emplace_back(json);
    }
  });
  if (pl.slot < 0) {
    VideoPlane::releaseWindow(pl.windowId);
    pl.windowId.clear();
    return fail("no media player free (the TV plays a few at a time)");
  }
  // The page's cookies (and Referer) reach the media through the runtime's proxy, which sends them
  std::string uri = pl.url;
  if (pl.headers.find("Cookie: ") != std::string::npos && (uri.rfind("http://", 0) == 0 || uri.rfind("https://", 0) == 0)) {
    std::vector<std::string> lines;
    for (size_t at = 0; at < pl.headers.size();) {
      size_t end = pl.headers.find("\r\n", at);
      if (end == std::string::npos) end = pl.headers.size();
      if (end > at) lines.push_back(pl.headers.substr(at, end - at));
      at = end + 2;
    }
    std::string proxied = HttpsBridge::proxyUrl(uri, lines);
    if (!proxied.empty()) uri = proxied;
  }
  folly::dynamic option = folly::dynamic::object("appId", launchedAppId());
  if (!pl.windowId.empty()) option["windowId"] = pl.windowId;
  folly::dynamic payload = folly::dynamic::object("option", option);
  if (const char* t = transportType(pl.url)) payload["mediaTransportType"] = t;
  std::printf("[webview] media %d: %s %s\n", pl.id, pl.video ? "video" : "audio", pl.url.c_str());
  if (!NativeMedia::load(pl.slot, uri, folly::toJson(payload))) {
    pl.settled = true;
    return fail("the TV's player could not load it");
  }
  pl.phase = RNW_WEBVIEW_MEDIA_OPENING;
}

void WebViewRenderer::stopPlayer(Player& pl) {
  if (pl.msp) {
    mediaSource()->destroy(pl.msp); // (waits for the decoder on a thread of its own)
    pl.msp = nullptr;
    VideoPlane::releaseWindow(pl.windowId);
    pl.windowId.clear();
    return;
  }
  if (pl.slot < 0) return;
  if (NativeMedia::unload(pl.slot) || pl.settled) {
    NativeMedia::release(pl.slot);
    VideoPlane::releaseWindow(pl.windowId);
  } else { // still loading: NDL refuses to unload it yet
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    dropped_.push_back({pl.slot, pl.windowId, pl.inbox, now + 180});
  }
  pl.slot = -1;
  pl.windowId.clear();
}

void WebViewRenderer::report(View& v, const Player& pl) {
  if (!v.page) return;
  rnw_webview_media_state st{};
  st.phase = pl.seeking ? RNW_WEBVIEW_MEDIA_SEEKING : pl.phase;
  st.position = pl.position;
  st.duration = pl.duration;
  st.video_width = pl.width;
  st.video_height = pl.height;
  st.buffering = pl.buffering ? 1 : 0;
  st.error = pl.error.c_str();
  api_->media_state(v.page, pl.id, &st);
}

// The media server's level and mute, by its mediaId (as mediaAudio.js does)
void WebViewRenderer::applyVolume(const Player& pl) {
  if (pl.mediaId.empty() || !pl.volumeSet) return;
  const auto id = folly::toJson(pl.mediaId);
  lunaCall("luna://com.webos.media/setAudioMute", "{\"mediaId\":" + id + ",\"isMuteOn\":" + (pl.muted ? "true" : "false") + "}",
           [](std::string) {});
  const int level = pl.muted ? 0 : int(std::lround(std::clamp(pl.volume, 0.0, 1.0) * 100));
  lunaCall("luna://com.webos.media/setVolume",
           "{\"mediaId\":" + id + ",\"volume\":" + std::to_string(level) + ",\"ease\":{\"duration\":200,\"type\":\"Linear\"}}",
           [](std::string) {});
}

// The media server's play rate (as Video.js sets it): sound only at the normal rate, as the TV plays it
void WebViewRenderer::applyRate(const Player& pl) {
  if (pl.mediaId.empty() || !(pl.rate > 0)) return;
  folly::dynamic args = folly::dynamic::object("mediaId", pl.mediaId)("playRate", pl.rate)("audioOutput", pl.rate == 1);
  lunaCall("luna://com.webos.media/setPlayRate", folly::toJson(args), [](std::string) {});
}

// NDL's events since the last tick, as the page's media state; true if the picture's size changed
bool WebViewRenderer::mediaEvents(View& v, Player& pl) {
  std::vector<std::string> events;
  {
    std::lock_guard lock(pl.inbox->mutex);
    events.swap(pl.inbox->events);
  }
  bool resized = false;
  for (const auto& json : events) {
    folly::dynamic e;
    try {
      e = folly::parseJson(json);
    } catch (...) {
      continue;
    }
    if (!e.isObject()) continue;
    auto field = [&](const char* name) -> const folly::dynamic* { return e.get_ptr(name); };
    auto num = [](const folly::dynamic* d, const char* name, double fallback) {
      const folly::dynamic* x = d && d->isObject() ? d->get_ptr(name) : nullptr;
      return x && x->isNumber() ? x->asDouble() : fallback;
    };
    if (auto* d = field("loadCompleted")) {
      pl.loaded = pl.settled = true;
      if (d->isObject())
        if (auto* id = d->get_ptr("mediaId"); id && id->isString()) pl.mediaId = id->asString();
      if (pl.mediaId.empty())
        if (auto* id = e.get_ptr("mediaId"); id && id->isString()) pl.mediaId = id->asString();
      applyVolume(pl);
      if (pl.rate != 1) applyRate(pl);
      pl.phase = RNW_WEBVIEW_MEDIA_READY;
      report(v, pl);
      if (pl.startAt > 0 && NativeMedia::seek(pl.slot, (long long)std::llround(pl.startAt * 1000))) {
        pl.seeking = true;
        pl.position = pl.startAt;
      }
      pl.startAt = -1;
      if (pl.wantPlay && NativeMedia::play(pl.slot)) pl.phase = RNW_WEBVIEW_MEDIA_PLAYING;
      else pl.phase = RNW_WEBVIEW_MEDIA_PAUSED;
    } else if (auto* d = field("sourceInfo")) {
      const folly::dynamic* program = nullptr;
      if (auto* list = d->get_ptr("programInfo"); list && list->isArray() && !list->empty()) program = &(*list)[0];
      const double ms = num(program, "duration", 0);
      pl.duration = ms > 0 ? ms / 1000 : NAN;
      if (program && program->isObject())
        if (auto* tracks = program->get_ptr("videoTrackInfo"); tracks && tracks->isArray() && !tracks->empty()) {
          const int w = int(num(&(*tracks)[0], "width", 0)), h = int(num(&(*tracks)[0], "height", 0));
          if (w > 0 && h > 0 && (w != pl.width || h != pl.height)) {
            pl.width = w;
            pl.height = h;
            resized = true;
          }
        }
    } else if (auto* d = field("videoInfo")) {
      const int w = int(num(d, "width", 0)), h = int(num(d, "height", 0));
      if (w > 0 && h > 0 && (w != pl.width || h != pl.height)) {
        pl.width = w;
        pl.height = h;
        resized = true;
      }
    } else if (auto* d = field("currentTime")) {
      if (pl.seeking) continue; // not there yet
      pl.position = num(d, "currentTime", pl.position * 1000) / 1000;
    } else if (field("seekDone")) {
      pl.seeking = false;
    } else if (field("bufferingStart")) {
      pl.buffering = true;
    } else if (field("bufferingEnd")) {
      pl.buffering = false;
    } else if (field("endOfStream")) {
      pl.phase = RNW_WEBVIEW_MEDIA_ENDED;
      pl.wantPlay = false;
      if (pl.duration > 0) pl.position = pl.duration;
    } else if (auto* d = field("error")) {
      pl.settled = true;
      pl.phase = RNW_WEBVIEW_MEDIA_ERROR;
      const folly::dynamic* text = d->isObject() ? d->get_ptr("errorText") : nullptr;
      pl.error = text && text->isString() ? text->asString() : "the TV's player failed";
      std::fprintf(stderr, "[webview] media %d: %s\n", pl.id, json.c_str());
    } else {
      continue;
    }
    report(v, pl);
  }
  return resized;
}

// The direct player, when the app has it (lib/modules/libdirectplayer.so, loaded at start): it plays
// pages' MediaSource. Any thread.
const rnw_msp_api* WebViewRenderer::mediaSource() {
  std::lock_guard lock(mediaSourceMutex_); // (std::call_once here hung the page's engine thread on webOS 6)
  if (!mediaSourceLooked_) {
    mediaSourceLooked_ = true;
    void* lib = dlopen((appDir_ + "/lib/modules/libdirectplayer.so").c_str(), RTLD_NOW | RTLD_NOLOAD);
    using Entry = const rnw_msp_api* (*)();
    auto entry = lib ? reinterpret_cast<Entry>(dlsym(lib, "rnw_media_source_player")) : nullptr;
    const rnw_msp_api* api = entry ? entry() : nullptr;
    if (api && api->abi != RNW_MSP_ABI) api = nullptr;
    if (api && *api->unavailable()) {
      std::printf("[webview] no MediaSource: %s\n", api->unavailable());
      api = nullptr;
    }
    std::printf("[webview] MediaSource %s\n", api ? "by the direct player" : "not offered (no @react-native-webos/direct-player)");
    mediaSource_ = api;
  }
  return mediaSource_;
}

// A MediaSource player's state, as the page's media state; true if the picture's size changed
bool WebViewRenderer::mediaSourceState(View& v, Player& pl) {
  rnw_msp_status s;
  mediaSource()->status(pl.msp, &s);
  static const int kPhase[] = {RNW_WEBVIEW_MEDIA_OPENING, RNW_WEBVIEW_MEDIA_READY,   RNW_WEBVIEW_MEDIA_PLAYING,
                               RNW_WEBVIEW_MEDIA_PAUSED,  RNW_WEBVIEW_MEDIA_SEEKING, RNW_WEBVIEW_MEDIA_ENDED,
                               RNW_WEBVIEW_MEDIA_ERROR};
  const int phase = s.state >= 0 && s.state <= RNW_MSP_ERROR ? kPhase[s.state] : RNW_WEBVIEW_MEDIA_OPENING;
  const bool resized = s.width != pl.width || s.height != pl.height;
  const bool moved = std::abs(s.position - pl.reportedAt) >= 0.25;
  if (!resized && !moved && phase == pl.phase && (s.buffering != 0) == pl.buffering) return false;
  pl.width = s.width;
  pl.height = s.height;
  pl.phase = phase;
  pl.buffering = s.buffering != 0;
  pl.position = s.position;
  pl.reportedAt = s.position;
  if (phase == RNW_WEBVIEW_MEDIA_ERROR && pl.error.empty()) {
    pl.error = s.error;
    std::fprintf(stderr, "[webview] media %d: %s\n", pl.id, s.error);
  }
  report(v, pl);
  return resized;
}

// The window over the element: the picture fitted in its box (as object-fit: contain), cut to what of
// the WebView is on screen
void WebViewRenderer::placeWindow(const Player& pl) {
  const int* p = pl.placed;
  if (pl.msp && pl.windowId.empty()) { // before webOS 5: the direct player places the picture
    auto fit = VideoPlane::fit(VideoPlane::Fit::Contain, pl.width, pl.height, p[0], p[1], p[2], p[3]);
    mediaSource()->set_area(pl.msp, fit.x, fit.y, fit.w, fit.h);
    return;
  }
  if (pl.windowId.empty() && pl.slot >= 0) { // webOS 4: NDL places the picture itself
    auto fit = VideoPlane::fit(VideoPlane::Fit::Contain, pl.width, pl.height, p[0], p[1], p[2], p[3]);
    ndlPlaceVideo(pl.slot, fit.x, fit.y, fit.w, fit.h);
    return;
  }
  VideoPlane::setWindow(pl.windowId, pl.width, pl.height, p[0], p[1], p[2], p[3], VideoPlane::Fit::Contain, p + 4);
}

// Keeps the screensaver away while a page's video plays (as keepAwake.js does for <Video>): its
// no-input timer in com.webos.service.nop is reset every 30 s
void WebViewRenderer::keepAwake(bool playing, double now) {
  if (!playing || now < nextAwake_) return;
  nextAwake_ = now + 30;
  if (screenSaverTimer_.empty()) {
    screenSaverTimer_ = "[TIMER]ScreenSaver:130";
    lunaCall("luna://com.webos.service.config/getConfigs",
             "{\"configNames\":[\"com.webos.service.nop.screenSaverTimeout\"]}", [this](std::string reply) {
               try {
                 auto r = folly::parseJson(reply);
                 auto* c = r.get_ptr("configs");
                 auto* s = c && c->isObject() ? c->get_ptr("com.webos.service.nop.screenSaverTimeout") : nullptr;
                 if (s && s->isNumber()) {
                   std::lock_guard lock(fontMutex_); // a small lock this thread shares with the UI thread
                   screenSaverTimer_ = "[TIMER]ScreenSaver:" + std::to_string(s->asInt());
                 }
               } catch (...) {
               }
             });
  }
  std::string timer;
  {
    std::lock_guard lock(fontMutex_);
    timer = screenSaverTimer_;
  }
  lunaCall("luna://com.webos.service.nop/removeNopTimer", "{\"timerId\":" + folly::toJson(timer) + ",\"option\":\"reset\"}",
           [](std::string) {});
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
        // the op's alpha is the element's CSS opacity (an icon under opacity: 0 is not seen)
        painter.drawImage(mat4Mul(model, mat4Translate(x, y)), bw, bh, radii, t.id, dest, opacity * op.a / 255.f, op.image_id);
        break;
      }
      case RNW_WEBVIEW_VIDEO: {
        // the TV's video plane shows through where its player plays (once the picture's size is
        // known); before that, and for players not started, a black box
        auto pit = v.players.find(op.media);
        Player* pl = pit != v.players.end() ? pit->second.get() : nullptr;
        const Mat4 at = mat4Mul(model, mat4Translate(x, y));
        if (pl && pl->video && (pl->slot >= 0 || pl->msp) && pl->width > 0 && pl->height > 0) {
          painter.punchHole(at, bw, bh, radii);
          // UI pixels (the app's 1920x1080), cut to the WebView and the element's clip
          const float k = 1 / pointScale_;
          float c0 = ox, c1 = oy, c2 = ox + w, c3 = oy + h;
          if (op.clipped) {
            c0 = std::max(c0, ox + (op.clip.x - sx) * s);
            c1 = std::max(c1, oy + (op.clip.y - sy) * s);
            c2 = std::min(c2, ox + (op.clip.x + op.clip.w - sx) * s);
            c3 = std::min(c3, oy + (op.clip.y + op.clip.h - sy) * s);
          }
          const int place[10] = {int(std::lround((ox + x) * k)), int(std::lround((oy + y) * k)), int(std::lround(bw * k)),
                                int(std::lround(bh * k)),         int(std::lround(c0 * k)),     int(std::lround(c1 * k)),
                                int(std::lround(c2 * k)),         int(std::lround(c3 * k)),     pl->width,
                                pl->height};
          if (!std::equal(place, place + 10, pl->placed)) {
            std::copy(place, place + 10, pl->placed);
            placeWindow(*pl);
            // webOS 6 keeps a window hidden that was placed before the frame clearing its hole was
            // shown: placed again once it is (as GLMountingManager does for <Video>)
            const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
            pl->replaceAt = {now + 0.3, now + 1.0};
          }
        } else {
          BoxStyle b;
          b.width = bw;
          b.height = bh;
          b.fill = {0, 0, 0, 1};
          b.opacity = opacity;
          painter.drawBox(at, b);
        }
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
