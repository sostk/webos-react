// SPDX-License-Identifier: MIT
// liblightwebview.so: Lightwebview's engine behind the runtime's WebView contract
// (react-native-webos/WebViewEngine.h). Each page runs its scripts and layout on a thread of its own;
// the runtime draws the display lists it makes and gives it the remote.
#include <react-native-webos/WebViewEngine.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <cstring>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "lightwebview.hpp"
#include "lightwebview_render.hpp"
#include "net.hpp"  // the engine's HTTP request (built with LWV_EXTERNAL_HTTP: the runtime makes it)

namespace {

std::string json_string(const std::string &s) {
  std::string out = "\"";
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", c);
          out += buf;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  return out + "\"";
}

std::string str(const char *s) { return s != nullptr ? s : ""; }

// "Name: value" lines
std::vector<std::pair<std::string, std::string>> header_lines(const char *text) {
  std::vector<std::pair<std::string, std::string>> out;
  std::string all = str(text);
  size_t at = 0;
  while (at < all.size()) {
    size_t end = all.find('\n', at);
    if (end == std::string::npos) end = all.size();
    std::string line = all.substr(at, end - at);
    at = end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t colon = line.find(':');
    if (colon == std::string::npos || colon == 0) continue;
    size_t v = colon + 1;
    while (v < line.size() && line[v] == ' ') ++v;
    out.emplace_back(line.substr(0, colon), line.substr(v));
  }
  return out;
}

class HostFonts final : public lwv::render::Fonts {
 public:
  explicit HostFonts(const rnw_webview_host &host) : host_(host) {}
  int open(const std::string &families, float size, int weight, bool italic, lwv::render::FontInfo *info) override {
    lwv::render::FontInfo i;
    const int font = host_.font_open(host_.user, families.c_str(), size, weight, italic ? 1 : 0, &i.ascent, &i.descent,
                                     &i.height, &i.x_height);
    if (info != nullptr) *info = i;
    return font;
  }
  float width(int font, std::string_view utf8) override {
    return host_.font_width(host_.user, font, utf8.data(), utf8.size());
  }

 private:
  const rnw_webview_host &host_;
};

class HostImages final : public lwv::render::ImageDecoder {
 public:
  explicit HostImages(const rnw_webview_host &host) : host_(host) {}
  std::shared_ptr<const lwv::render::Image> decode(const std::string &bytes) override {
    int w = 0, h = 0;
    uint8_t *rgba = nullptr;
    if (!host_.image_decode(host_.user, reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size(), &w, &h, &rgba) ||
        rgba == nullptr || w <= 0 || h <= 0) {
      std::free(rgba);
      return nullptr;
    }
    auto image = std::make_shared<lwv::render::Image>();
    image->width = w;
    image->height = h;
    image->rgba.assign(rgba, rgba + size_t(w) * size_t(h) * 4);
    std::free(rgba);
    return image;
  }

 private:
  const rnw_webview_host &host_;
};

// The script each main document gets first: react-native-webview's window.ReactNativeWebView, and the
// app's messages as "message" events on window and document (as on Android).
const char *kBridge = R"JS((function () {
  if (typeof lwvHost === 'undefined' || window.ReactNativeWebView) return;
  window.ReactNativeWebView = { postMessage: function (data) { lwvHost.postMessage(String(data)); } };
  lwvHost.addEventListener('message', function (e) {
    window.dispatchEvent(new MessageEvent('message', { data: e.data }));
    document.dispatchEvent(new MessageEvent('message', { data: e.data }));
  });
})();
)JS";

// What the engine is built to take from the runtime instead of carrying it (patches/): IDNA from the TV's
// ICU (lexbor without its Unicode tables) and HTTP (the engine without its own libcurl loader). These
// belong to the runtime, not to a page: set from the first page's host, kept after it goes, called with
// a NULL user.
struct Runtime {
  std::atomic<int (*)(void *, const char *, size_t, char *, size_t)> idna_to_ascii{nullptr};
  std::atomic<long (*)(void *, const rnw_webview_request *, char *, size_t)> http{nullptr};
} g_runtime;

// A display list as the contract's ops, with stable ids for its images.
struct Frame : rnw_webview_frame {
  std::shared_ptr<const lwv::render::DisplayList> list;
  std::vector<rnw_webview_op> converted;
};

}  // namespace

extern "C" int lxb_url_idna_to_ascii_external(const unsigned char *in, size_t length, unsigned char *out,
                                              size_t *out_length) {
  // lexbor's status codes: LXB_STATUS_OK 0, LXB_STATUS_ERROR 1
  const auto idna = g_runtime.idna_to_ascii.load();
  if (idna == nullptr) return 1;
  const int n = idna(nullptr, reinterpret_cast<const char *>(in), length, reinterpret_cast<char *>(out), *out_length);
  if (n < 0 || size_t(n) > *out_length) return 1;
  *out_length = size_t(n);
  return 0;
}

namespace lwv {
long external_http_perform(const HttpRequest &request, const std::string &user_agent,
                           const std::function<void(const char *, size_t)> &on_header,
                           const std::function<void(const char *, size_t)> &on_body,
                           const std::function<bool()> &cancelled, std::string *error) {
  const auto http = g_runtime.http.load();
  if (http == nullptr) {
    *error = "no HTTP from the runtime";
    return 0;
  }
  std::string headers;
  for (const auto &[k, v] : request.headers) headers += k + ": " + v + "\r\n";
  struct Calls {
    const std::function<void(const char *, size_t)> &header, &body;
    const std::function<bool()> &cancelled;
  } calls{on_header, on_body, cancelled};
  rnw_webview_request r{};
  r.method = request.method.c_str();
  r.url = request.url.c_str();
  r.headers = headers.c_str();
  r.body = request.body.data();
  r.body_length = request.body.size();
  r.timeout_ms = request.timeout_ms;
  r.user_agent = user_agent.c_str();
  r.context = &calls;
  r.on_header = [](void *c, const char *p, size_t n) { static_cast<Calls *>(c)->header(p, n); };
  r.on_body = [](void *c, const char *p, size_t n) { static_cast<Calls *>(c)->body(p, n); };
  r.cancelled = [](void *c) { return static_cast<Calls *>(c)->cancelled() ? 1 : 0; };
  char why[512] = "";
  const long status = http(nullptr, &r, why, sizeof why);
  *error = why;
  return status;
}
}  // namespace lwv

// The page's <video> and <audio>, played by the runtime (host->media); engine thread.
class HostMedia : public lwv::MediaHost {
 public:
  explicit HostMedia(const rnw_webview_host &host) : host_(host) {}
  void load(int id, bool video, const std::string &url, const std::vector<std::pair<std::string, std::string>> &headers,
            bool autoplay) override {
    std::string lines;
    for (const auto &[name, value] : headers) lines += name + ": " + value + "\r\n";
    rnw_webview_media m{};
    m.command = RNW_WEBVIEW_MEDIA_LOAD;
    m.id = id;
    m.url = url.c_str();
    m.headers = lines.c_str();
    m.video = video ? 1 : 0;
    m.autoplay = autoplay ? 1 : 0;
    send(m);
  }
  void play(int id) override { send(command(RNW_WEBVIEW_MEDIA_PLAY, id)); }
  void pause(int id) override { send(command(RNW_WEBVIEW_MEDIA_PAUSE, id)); }
  void seek(int id, double seconds) override {
    rnw_webview_media m = command(RNW_WEBVIEW_MEDIA_SEEK, id);
    m.seconds = seconds;
    send(m);
  }
  void set_volume(int id, double volume, bool muted) override {
    rnw_webview_media m = command(RNW_WEBVIEW_MEDIA_VOLUME, id);
    m.volume = volume;
    m.muted = muted ? 1 : 0;
    send(m);
  }
  void unload(int id) override { send(command(RNW_WEBVIEW_MEDIA_UNLOAD, id)); }
  bool mse_supported(const std::string &mime) const override {
    return host_.mse_supported != nullptr && host_.mse_supported(host_.user, mime.c_str()) != 0;
  }
  void mse_open(int id, bool video, bool autoplay) override {
    rnw_webview_media m = command(RNW_WEBVIEW_MEDIA_MSE_OPEN, id);
    m.video = video ? 1 : 0;
    m.autoplay = autoplay ? 1 : 0;
    send(m);
  }
  void mse_add_buffer(int id, int buffer, const std::string &mime) override {
    rnw_webview_media m = command(RNW_WEBVIEW_MEDIA_MSE_BUFFER, id);
    m.buffer = buffer;
    m.url = mime.c_str();
    send(m);
  }
  void mse_append(int id, int buffer, std::shared_ptr<const lwv::MseSegment> s) override {
    if (!s) return;
    rnw_webview_media m = command(RNW_WEBVIEW_MEDIA_MSE_APPEND, id);
    m.buffer = buffer;
    m.init = s->init ? 1 : 0;
    m.seconds = s->start;
    m.end = s->end;
    m.bytes = reinterpret_cast<const uint8_t *>(s->bytes.data());
    m.length = s->bytes.size();
    send(m);
  }
  void mse_remove(int id, int buffer, double start, double end) override {
    rnw_webview_media m = command(RNW_WEBVIEW_MEDIA_MSE_REMOVE, id);
    m.buffer = buffer;
    m.seconds = start;
    m.end = end;
    send(m);
  }
  void mse_duration(int id, double seconds) override {
    rnw_webview_media m = command(RNW_WEBVIEW_MEDIA_MSE_DURATION, id);
    m.seconds = seconds;
    send(m);
  }
  void mse_end(int id, bool ended) override {
    rnw_webview_media m = command(RNW_WEBVIEW_MEDIA_MSE_END, id);
    m.ended = ended ? 1 : 0;
    send(m);
  }
  void set_rate(int id, double rate) override {
    rnw_webview_media m = command(RNW_WEBVIEW_MEDIA_RATE, id);
    m.rate = rate;
    send(m);
  }

 private:
  static rnw_webview_media command(int c, int id) {
    rnw_webview_media m{};
    m.command = c;
    m.id = id;
    m.url = "";
    m.headers = "";
    return m;
  }
  void send(const rnw_webview_media &m) { host_.media(host_.user, &m); }
  const rnw_webview_host &host_;
};

struct rnw_webview {
  rnw_webview_host host{};
  lwv::Options options;
  std::unique_ptr<lwv::Browser> browser;
  std::unique_ptr<HostFonts> fonts;
  std::unique_ptr<HostImages> images;
  std::unique_ptr<lwv::render::Page> page;  // made and used on the engine thread
  std::thread thread;
  std::atomic<bool> quit{false};
  std::atomic<bool> started{false};

  // the viewport, for focus moves and scrolling from the UI thread
  std::atomic<int> width{1280}, height{720};
  std::atomic<uintptr_t> focused{0};  // the element the remote focuses (focus list id), 0 none
  std::atomic<int> cursor{0};

  // scripts for each main document
  std::string before, after;

  // the frame last converted, by display list
  std::mutex frame_mutex;
  std::shared_ptr<Frame> frame;
  std::unordered_map<const lwv::render::Image *, std::pair<std::weak_ptr<const lwv::render::Image>, uint64_t>> image_ids;
  uint64_t next_image_id = 1;

  std::string title;
  bool could_go_back = false;

  void event(const char *type, const std::string &json) { host.event(host.user, type, json.c_str()); }
  void invalidate() { host.invalidate(host.user); }
  void post(std::function<void()> fn) {
    if (browser) browser->post(std::move(fn));
  }

  void run();
  void apply_scripts() { browser->set_user_scripts(std::string(kBridge) + before, after); }
  void history_changed() {
    const bool can = browser->can_go_back();
    if (can == could_go_back) return;
    could_go_back = can;
    event("history", std::string("{\"canGoBack\":") + (can ? "true" : "false") + "}");
  }
  std::shared_ptr<Frame> convert(const std::shared_ptr<const lwv::render::DisplayList> &list);
};

void rnw_webview::run() {
  fonts = std::make_unique<HostFonts>(host);
  images = std::make_unique<HostImages>(host);
  page = std::make_unique<lwv::render::Page>(*browser, *fonts, *images);
  page->set_viewport(width, height);
  apply_scripts();
  started = true;
  uint64_t seen_moves = 0;
  while (!quit) {
    browser->run_for(16);
    if (quit) break;
    bool changed = page->update();
    if (page->update_focus_list()) {
      // the page moved its focus itself (a click, focus(), a new document): the remote's follows
      auto list = page->focus_list();
      if (list && list->page_moves != seen_moves) {
        seen_moves = list->page_moves;
        focused = list->focused;
      }
      changed = true;
    }
    if (auto list = page->display_list(); list && list->title != title) {
      title = list->title;
      event("title", "{\"title\":" + json_string(title) + "}");
    }
    if (changed) invalidate();
  }
  browser->flush();
  page.reset();
  browser.reset();  // on the thread that made it
}

std::shared_ptr<Frame> rnw_webview::convert(const std::shared_ptr<const lwv::render::DisplayList> &list) {
  auto f = std::make_shared<Frame>();
  f->list = list;
  f->converted.reserve(list->ops.size());
  for (auto it = image_ids.begin(); it != image_ids.end();) it = it->second.first.expired() ? image_ids.erase(it) : std::next(it);
  for (const auto &op : list->ops) {
    rnw_webview_op o{};
    o.kind = static_cast<uint8_t>(op.kind);
    o.r = op.color.r;
    o.g = op.color.g;
    o.b = op.color.b;
    o.a = op.color.a;
    o.clipped = op.clipped ? 1 : 0;
    o.box = {op.box.x, op.box.y, op.box.w, op.box.h};
    o.clip = {op.clip.x, op.clip.y, op.clip.w, op.clip.h};
    o.radius = op.radius;
    o.width = op.width;
    o.font = op.font;
    o.text = op.text.data();
    o.text_length = static_cast<uint32_t>(op.text.size());
    if (op.image) {
      auto &slot = image_ids[op.image.get()];
      if (slot.first.expired()) slot = {op.image, next_image_id++};
      o.rgba = op.image->rgba.data();
      o.image_width = op.image->width;
      o.image_height = op.image->height;
      o.image_id = slot.second;
    }
    o.media = op.media;
    f->converted.push_back(o);
  }
  f->ops = f->converted.data();
  f->count = f->converted.size();
  f->width = list->width;
  f->height = list->height;
  f->background[0] = list->background.r;
  f->background[1] = list->background.g;
  f->background[2] = list->background.b;
  f->background[3] = list->background.a;
  f->version = list->version;
  return f;
}

namespace {

// ---- focus moves for the remote, on the UI thread over the page's last focus list

struct Rect {
  float x, y, w, h;
  float r() const { return x + w; }
  float b() const { return y + h; }
};

// The best focusable that way from `from` (document coordinates), among those at least partly in the
// viewport `view`; 0 if none.
// from_edge: `from` is the viewport's edge, not an element: the nearest that way wins, then reading
// order across the move (leftmost, topmost), not the one nearest the middle.
uintptr_t next_focus(const lwv::render::FocusList &list, Rect from, int dir, Rect view, bool from_edge) {
  uintptr_t best = 0;
  float best_score = 0;
  bool best_beam = false;
  for (const auto &item : list.items) {
    const Rect c{item.box.x, item.box.y, item.box.w, item.box.h};
    if (c.w <= 0 || c.h <= 0) continue;
    if (c.b() <= view.y || c.y >= view.b() || c.r() <= view.x || c.x >= view.r()) continue;
    float major, minor;
    bool beam;
    switch (dir) {
      case 0:  // up
        if (c.b() > from.y + 1) continue;
        major = from.y - c.b();
        minor = (c.x + c.w / 2) - (from.x + from.w / 2);
        beam = c.x < from.r() && c.r() > from.x;
        break;
      case 1:  // down
        if (c.y < from.b() - 1) continue;
        major = c.y - from.b();
        minor = (c.x + c.w / 2) - (from.x + from.w / 2);
        beam = c.x < from.r() && c.r() > from.x;
        break;
      case 2:  // left
        if (c.r() > from.x + 1) continue;
        major = from.x - c.r();
        minor = (c.y + c.h / 2) - (from.y + from.h / 2);
        beam = c.y < from.b() && c.b() > from.y;
        break;
      default:  // right
        if (c.x < from.r() - 1) continue;
        major = c.x - from.r();
        minor = (c.y + c.h / 2) - (from.y + from.h / 2);
        beam = c.y < from.b() && c.b() > from.y;
        break;
    }
    major = std::max(major, 0.0f);
    if (from_edge) minor = dir < 2 ? c.x - view.x : c.y - view.y;
    // in the beam (overlapping across the move) wins; then Android's FocusFinder weighting
    const float score = 13 * major * major + minor * minor;
    if (best == 0 || (beam && !best_beam) || (beam == best_beam && score < best_score)) {
      best = item.id;
      best_score = score;
      best_beam = beam;
    }
  }
  return best;
}

const lwv::render::FocusList::Item *find_item(const lwv::render::FocusList &list, uintptr_t id) {
  for (const auto &item : list.items)
    if (item.id == id) return &item;
  return nullptr;
}

// ---- the contract

rnw_webview *create(const rnw_webview_host *host, const rnw_webview_config *config) {
  if (host == nullptr || host->font_open == nullptr || host->font_width == nullptr || host->image_decode == nullptr ||
      host->invalidate == nullptr || host->event == nullptr)
    return nullptr;
  auto *p = new rnw_webview();
  p->host = *host;
  if (host->idna_to_ascii != nullptr) g_runtime.idna_to_ascii = host->idna_to_ascii;
  if (host->http != nullptr) g_runtime.http = host->http;
  lwv::Options &o = p->options;
  if (host->media != nullptr) o.media = std::make_shared<HostMedia>(p->host);
  if (config != nullptr) {
    if (!str(config->user_agent).empty()) o.user_agent = config->user_agent;
    o.data_dir = str(config->data_dir);
    if (config->width > 0) p->width = config->width;
    if (config->height > 0) p->height = config->height;
    o.accept_cookies = config->cookies != 0;
    o.dom_storage = config->storage != 0;
    o.block_regex = str(config->block);
  }
  o.viewport_width = p->width;
  o.viewport_height = p->height;
  o.timeout_ms = 30000;
  o.memory_limit = size_t(512) << 20;  // pages hold downloaded video segments (the JS heap counts them)
  o.script_timeout_ms = 120000;  // one script may run this long: some embed pages compute for a minute on a TV
  o.on_load_started = [p](const std::string &url) { p->event("loadStart", "{\"url\":" + json_string(url) + "}"); };
  o.on_load_finished = [p](const std::string &url, const std::string &error) {
    p->history_changed();
    p->event("loadEnd", "{\"url\":" + json_string(url) + ",\"error\":" + json_string(error) + "}");
  };
  o.on_url_changed = [p](const std::string &url) {
    p->history_changed();
    p->event("urlChange", "{\"url\":" + json_string(url) + "}");
  };
  o.on_navigation = [p](const std::string &url) {
    return p->host.should_navigate == nullptr || p->host.should_navigate(p->host.user, url.c_str()) != 0;
  };
  o.on_host_message = [p](const std::string &text) { p->event("message", "{\"data\":" + json_string(text) + "}"); };
  o.on_console = [p](const std::string &level, const std::string &text) {
    p->event("console", "{\"level\":" + json_string(level) + ",\"text\":" + json_string(text) + "}");
  };
  // QuickJS checks its stack against the thread that made its runtime: the Browser is made on the
  // engine thread, and create() waits for it so the other calls can queue work at once
  std::promise<void> made;
  auto ready = made.get_future();
  p->thread = std::thread([p, &made] {
    p->browser = std::make_unique<lwv::Browser>(p->options);
    made.set_value();
    p->run();
  });
  ready.wait();
  return p;
}

void destroy(rnw_webview *p) {
  if (p == nullptr) return;
  p->quit = true;
  p->browser->post([] {});  // wakes run_for
  if (p->thread.joinable()) p->thread.join();
  delete p;
}

void load_url(rnw_webview *p, const char *url, const char *headers) {
  auto h = header_lines(headers);
  p->post([p, u = str(url), h] { p->browser->open(u, h); });
}

void load_html(rnw_webview *p, const char *html, const char *base_url) {
  p->post([p, h = str(html), b = str(base_url)] { p->browser->open_html(h, b); });
}

void reload(rnw_webview *p) {
  p->post([p] { p->browser->reload(); });
}

void go_back(rnw_webview *p) {
  p->post([p] {
    p->browser->back();
    p->history_changed();
  });
}

void stop(rnw_webview *p) { p->browser->stop(); }

void evaluate(rnw_webview *p, const char *script, int id) {
  p->post([p, s = str(script), id] {
    const std::string result = p->browser->evaluate(s);
    if (id != 0) {
      const bool error = result.rfind("Error:", 0) == 0;
      p->event("evaluated", "{\"id\":" + std::to_string(id) + ",\"result\":" + (error ? json_string(result) : result) +
                                ",\"error\":" + (error ? "true" : "false") + "}");
    }
  });
}

void set_injected(rnw_webview *p, const char *script, int before) {
  p->post([p, s = str(script), before] {
    (before ? p->before : p->after) = s;
    p->apply_scripts();
  });
}

void post_message(rnw_webview *p, const char *text) {
  p->post([p, t = str(text)] { p->browser->post_message(t); });
}

void set_viewport(rnw_webview *p, int width, int height) {
  if (width <= 0 || height <= 0) return;
  p->width = width;
  p->height = height;
  p->post([p, width, height] {
    if (p->page) p->page->set_viewport(width, height);
  });
}

int move(rnw_webview *p, int dir, bool entering) {
  if (!p->started) return 0;
  auto list = p->page->focus_list();
  auto shown = p->page->display_list();
  const float sx = p->page->scroll_x(), sy = p->page->scroll_y();
  const float vw = float(p->width.load()), vh = float(p->height.load());
  const Rect view{sx, sy, vw, vh};
  // from the focused element if it is on screen, else from the viewport's edge behind the move
  Rect from{sx, sy, vw, 0};
  if (dir == 0) from = {sx, sy + vh, vw, 0};
  if (dir == 2) from = {sx + vw, sy, 0, vh};
  if (dir == 3) from = {sx, sy, 0, vh};
  bool from_edge = true;
  if (list && !entering) {
    if (const auto *item = find_item(*list, p->focused)) {
      const Rect c{item->box.x, item->box.y, item->box.w, item->box.h};
      if (c.b() > view.y && c.y < view.b() && c.r() > view.x && c.x < view.r()) {
        from = c;
        from_edge = false;
      }
    }
  }
  if (list) {
    if (uintptr_t next = next_focus(*list, from, dir, view, from_edge)) {
      p->focused = next;
      // keep it in view: a step scrolls only as far as it must
      if (const auto *item = find_item(*list, next)) {
        float y = sy, x = sx;
        if (item->box.y < sy) y = item->box.y - 16;
        else if (item->box.y + item->box.h > sy + vh) y = std::min(item->box.y - 16, item->box.y + item->box.h - vh + 16);
        if (item->box.x < sx) x = item->box.x - 16;
        else if (item->box.x + item->box.w > sx + vw) x = item->box.x + item->box.w - vw + 16;
        p->page->scroll_to(x, y);
      }
      p->post([p, next] { p->page->focus(next); });
      p->invalidate();
      return 1;
    }
  }
  if (entering) return 0;
  // nothing that way on screen: scroll, while the page goes on
  const float docw = shown ? shown->width : vw, doch = shown ? shown->height : vh;
  const float step = (dir < 2 ? vh : vw) * 0.4f;
  const bool can = dir == 0 ? sy > 0.5f : dir == 1 ? sy + vh < doch - 0.5f : dir == 2 ? sx > 0.5f : sx + vw < docw - 0.5f;
  if (!can) return 0;
  p->page->scroll_by(dir == 2 ? -step : dir == 3 ? step : 0, dir == 0 ? -step : dir == 1 ? step : 0);
  p->invalidate();
  return 1;
}

int arrow(rnw_webview *p, int dir) { return move(p, dir, false); }
int enter(rnw_webview *p, int dir) { return move(p, dir, true); }

int activate(rnw_webview *p) {
  if (!p->started) return 0;
  auto list = p->page->focus_list();
  const auto *item = list ? find_item(*list, p->focused) : nullptr;
  if (item == nullptr) return 0;
  const bool text = item->text;
  const uintptr_t id = item->id;
  p->post([p, id] {
    p->page->focus(id);
    p->page->activate();
  });
  return text ? 1 : 0;
}

void type_text(rnw_webview *p, const char *utf8) {
  p->post([p, t = str(utf8)] { p->page->type_text(t); });
}

void edit_key(rnw_webview *p, const char *key) {
  p->post([p, k = str(key)] { p->page->edit_key(k); });
}

void click(rnw_webview *p, float x, float y) {
  p->post([p, x, y] { p->page->click(x, y); });
}

void scroll_by(rnw_webview *p, float dx, float dy) {
  if (!p->started) return;
  p->page->scroll_by(dx, dy);
  p->invalidate();
}

void hover(rnw_webview *p, float x, float y) {
  p->post([p, x, y] {
    const std::string kind = p->page->hit_kind(x, y);
    const int cursor = kind == "link" ? 1 : kind == "text" ? 2 : 0;
    if (p->cursor.exchange(cursor) != cursor) p->invalidate();
  });
}

// A frame handed to the runtime: the contract's struct first, so release() gets the holder back.
struct Held {
  rnw_webview_frame frame;
  std::shared_ptr<Frame> keep;  // the converted ops and the display list they point into
};

const rnw_webview_frame *acquire(rnw_webview *p) {
  if (!p->started) return nullptr;
  auto list = p->page->display_list();
  if (!list) return nullptr;
  auto *h = new Held();
  {
    std::lock_guard<std::mutex> lock(p->frame_mutex);
    if (!p->frame || p->frame->list != list) p->frame = p->convert(list);
    h->keep = p->frame;
  }
  // the ops are shared; the scroll position, focus and cursor are those of now
  h->frame = *h->keep;
  h->frame.scroll_x = p->page->scroll_x();
  h->frame.scroll_y = p->page->scroll_y();
  h->frame.cursor = p->cursor;
  h->frame.has_focus = 0;
  if (auto focus = p->page->focus_list()) {
    if (const auto *item = find_item(*focus, p->focused)) {
      h->frame.has_focus = 1;
      h->frame.focus = {item->box.x - h->frame.scroll_x, item->box.y - h->frame.scroll_y, item->box.w, item->box.h};
    }
  }
  return &h->frame;
}

void media_state(rnw_webview *p, int id, const rnw_webview_media_state *s) {
  if (p == nullptr || s == nullptr || !p->browser) return;
  static const lwv::MediaState::Phase kPhase[] = {
      lwv::MediaState::Phase::Idle,   lwv::MediaState::Phase::Opening, lwv::MediaState::Phase::Ready,
      lwv::MediaState::Phase::Playing, lwv::MediaState::Phase::Paused, lwv::MediaState::Phase::Seeking,
      lwv::MediaState::Phase::Ended,  lwv::MediaState::Phase::Error};
  if (s->phase < 0 || s->phase > RNW_WEBVIEW_MEDIA_ERROR) return;
  lwv::MediaState st;
  st.phase = kPhase[s->phase];
  st.position = s->position;
  st.duration = s->duration;
  st.video_width = s->video_width;
  st.video_height = s->video_height;
  st.buffering = s->buffering != 0;
  st.error = str(s->error);
  p->browser->media_state(id, st);
}

void release(rnw_webview *, const rnw_webview_frame *frame) {
  static_assert(offsetof(Held, frame) == 0);
  delete reinterpret_cast<const Held *>(frame);
}

const rnw_webview_api kApi = {
    RNW_WEBVIEW_ABI, create,   destroy,     load_url, load_html, reload, go_back, stop,  evaluate, set_injected,
    post_message,    set_viewport, arrow,   enter,    activate,  type_text, edit_key, click, scroll_by, hover,
    acquire,         release,  media_state,
};

}  // namespace

extern "C" __attribute__((visibility("default"))) const rnw_webview_api *rnw_webview_engine(void) { return &kApi; }
