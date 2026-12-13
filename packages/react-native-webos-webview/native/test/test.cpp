// SPDX-License-Identifier: MIT
// liblightwebview.so through the runtime's contract, on a PC: a page from markup, its scripts and
// messages, evaluate(), the display list, and focus moves with the remote's arrows.
#include <react-native-webos/WebViewEngine.h>
#include <curl/curl.h>
#include <dlfcn.h>

#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
std::mutex mutex;
std::condition_variable changed;
std::vector<std::pair<std::string, std::string>> events;
int frames = 0;

int font_open(void *, const char *, float size, int, int, float *ascent, float *descent, float *height, float *x_height) {
  *ascent = size * 0.8f;
  *descent = size * 0.2f;
  *height = size * 1.2f;
  *x_height = size * 0.5f;
  return 1;
}
float font_width(void *, int, const char *, size_t length) { return float(length) * 8; }  // 16px: 8 a byte
int image_decode(void *, const uint8_t *, size_t, int *, int *, uint8_t **) { return 0; }
// the runtime would ask the TV's ICU; this knows one name
int idna_to_ascii(void *, const char *utf8, size_t length, char *out, size_t size) {
  const std::string in(utf8, length), want = "b\xC3\xBC" "cher.example", ascii = "xn--bcher-kva.example";
  if (in != want || size < ascii.size()) return -1;
  std::memcpy(out, ascii.data(), ascii.size());
  return int(ascii.size());
}
// HTTP as the runtime makes it: the system's libcurl, opened at run time
long http(void *, const rnw_webview_request *r, char *error, size_t error_size) {
  static void *lib = dlopen("libcurl.so.4", RTLD_NOW);
  if (!lib) {
    std::snprintf(error, error_size, "no libcurl.so.4");
    return 0;
  }
#define FN(name) static auto name = reinterpret_cast<decltype(&::name)>(dlsym(lib, #name));
  FN(curl_easy_init) FN(curl_easy_setopt) FN(curl_easy_perform) FN(curl_easy_getinfo) FN(curl_easy_cleanup)
  FN(curl_easy_strerror) FN(curl_slist_append) FN(curl_slist_free_all)
#undef FN
  CURL *c = curl_easy_init();
  curl_slist *headers = nullptr;
  for (const char *p = r->headers; p && *p;) {
    const char *e = std::strstr(p, "\r\n");
    std::string line = e ? std::string(p, e) : std::string(p);
    headers = curl_slist_append(headers, line.c_str());
    p = e ? e + 2 : p + line.size();
  }
  using Write = size_t (*)(char *, size_t, size_t, void *);
  Write on_header = [](char *p, size_t s, size_t n, void *ud) -> size_t {
    auto *rq = static_cast<const rnw_webview_request *>(ud);
    rq->on_header(rq->context, p, s * n);
    return s * n;
  };
  Write on_body = [](char *p, size_t s, size_t n, void *ud) -> size_t {
    auto *rq = static_cast<const rnw_webview_request *>(ud);
    rq->on_body(rq->context, p, s * n);
    return s * n;
  };
  curl_easy_setopt(c, CURLOPT_URL, r->url);
  curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, r->timeout_ms);
  curl_easy_setopt(c, CURLOPT_USERAGENT, r->user_agent);
  curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
  curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, on_header);
  curl_easy_setopt(c, CURLOPT_HEADERDATA, r);
  curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_body);
  curl_easy_setopt(c, CURLOPT_WRITEDATA, r);
  if (std::strcmp(r->method, "GET") != 0) {
    if (std::strcmp(r->method, "POST") != 0) curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, r->method);
    curl_easy_setopt(c, CURLOPT_POSTFIELDS, r->body);
    curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE, long(r->body_length));
  }
  long status = 0;
  const CURLcode rc = curl_easy_perform(c);
  if (rc == CURLE_OK) curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &status);
  else std::snprintf(error, error_size, "%s", curl_easy_strerror(rc));
  curl_easy_cleanup(c);
  curl_slist_free_all(headers);
  return status;
}

void invalidate(void *) {
  std::lock_guard<std::mutex> lock(mutex);
  ++frames;
  changed.notify_all();
}
void event(void *, const char *type, const char *json) {
  std::lock_guard<std::mutex> lock(mutex);
  events.emplace_back(type, json);
  changed.notify_all();
}

// media commands the page sent: "load <id> <url> autoplay=<n>", "play <id>", ...
std::vector<std::string> media_log;
void media(void *, const rnw_webview_media *m) {
  static const char *const kNames[] = {"load", "play", "pause", "seek", "volume", "unload", "rate",
                                       "mse-open", "mse-buffer", "mse-append", "mse-remove", "mse-duration", "mse-end"};
  std::string line = std::string(m->command >= 0 && m->command <= 12 ? kNames[m->command] : "?") + " " + std::to_string(m->id);
  if (m->command == RNW_WEBVIEW_MEDIA_MSE_OPEN) line += " video=" + std::to_string(m->video);
  if (m->command == RNW_WEBVIEW_MEDIA_MSE_BUFFER) line += " " + std::to_string(m->buffer) + " " + m->url;
  if (m->command == RNW_WEBVIEW_MEDIA_MSE_DURATION) line += " " + std::to_string(int(m->seconds));
  if (m->command == RNW_WEBVIEW_MEDIA_MSE_END) line += " " + std::to_string(m->ended);
  if (m->command == RNW_WEBVIEW_MEDIA_RATE) line += " " + std::to_string(m->rate).substr(0, 3);
  if (m->command == RNW_WEBVIEW_MEDIA_LOAD)
    line += std::string(" ") + m->url + " autoplay=" + std::to_string(m->autoplay) + " video=" + std::to_string(m->video) +
            (std::strstr(m->headers, "Referer: ") ? " referer" : "");
  std::lock_guard<std::mutex> lock(mutex);
  media_log.push_back(line);
  changed.notify_all();
}
// MediaSource for H.264 and AAC in MP4 only
int mse_supported(void *, const char *mime) {
  const std::string m = mime;
  return m.rfind("video/mp4", 0) == 0 && m.find("avc1") != std::string::npos ? 1 : m.rfind("audio/mp4", 0) == 0 ? 1 : 0;
}

// waits for a media command starting with `prefix`; its player id in *id
bool wait_media(const std::string &prefix, int *id = nullptr) {
  std::unique_lock<std::mutex> lock(mutex);
  return changed.wait_for(lock, std::chrono::seconds(10), [&] {
    for (auto &l : media_log)
      if (l.rfind(prefix, 0) == 0) {
        if (id) *id = std::atoi(l.c_str() + l.find(' ') + 1);
        return true;
      }
    return false;
  });
}

// waits for the page's display list to have a text op containing `has` (and no VIDEO op, if `no_video`)
bool wait_text(rnw_webview *page, const rnw_webview_api *api, const std::string &has, bool no_video = false) {
  for (int i = 0; i < 50; ++i) {
    bool found = false, video = false;
    if (const rnw_webview_frame *f = api->acquire(page)) {
      for (size_t k = 0; k < f->count; ++k) {
        const auto &op = f->ops[k];
        if (op.kind == RNW_WEBVIEW_TEXT && std::string(op.text, op.text_length).find(has) != std::string::npos) found = true;
        if (op.kind == RNW_WEBVIEW_VIDEO) video = true;
      }
      api->release(page, f);
    }
    if (found && !(no_video && video)) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  return false;
}

// waits for an event of this type whose JSON contains `has`
bool wait_event(const char *type, const std::string &has, std::string *json = nullptr) {
  std::unique_lock<std::mutex> lock(mutex);
  return changed.wait_for(lock, std::chrono::seconds(10), [&] {
    for (auto &[t, j] : events)
      if (t == type && j.find(has) != std::string::npos) {
        if (json) *json = j;
        return true;
      }
    return false;
  });
}

int failures = 0;
void check(bool ok, const char *what) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) ++failures;
}

const char *kPage = R"HTML(<!doctype html><html><head><title>Test page</title></head>
<body style="margin:0">
<a id="a" href="#one" style="display:block;height:40px">first link</a>
<a id="b" href="#two" style="display:block;height:40px">second link</a>
<input id="t" style="display:block;height:30px">
<script>
  ReactNativeWebView.postMessage('hello ' + innerWidth + 'x' + innerHeight + ' ' + (window.before || 'no-before'));
  window.addEventListener('message', (e) => ReactNativeWebView.postMessage('echo ' + e.data));
  window.addEventListener('resize', () => ReactNativeWebView.postMessage('resized ' + innerWidth));
</script>
</body></html>)HTML";
}  // namespace

int main(int argc, char **argv) {
  const std::string server = argc > 1 ? argv[1] : "";
  const rnw_webview_api *api = rnw_webview_engine();
  check(api != nullptr && api->abi == RNW_WEBVIEW_ABI, "the library's ABI");
  rnw_webview_host host{nullptr, font_open, font_width, image_decode, invalidate, event, nullptr, idna_to_ascii, http, media, mse_supported};
  rnw_webview_config config{nullptr, "", 640, 360, 1, 1, nullptr};
  rnw_webview *page = api->create(&host, &config);
  check(page != nullptr, "create");
  api->set_injected(page, "window.before = 'before-ran';", 1);
  api->set_injected(page, "ReactNativeWebView.postMessage('after ' + document.title);", 0);
  api->load_html(page, kPage, "https://example.test/page");

  check(wait_event("loadStart", "https://example.test/page"), "loadStart");
  check(wait_event("message", "hello 640x360 before-ran"), "page script, ReactNativeWebView and the before script");
  check(wait_event("loadEnd", "\"error\":\"\""), "loadEnd");
  check(wait_event("message", "after Test page"), "the injected script after load");
  check(wait_event("title", "Test page"), "title");

  api->post_message(page, "ping");
  check(wait_event("message", "echo ping"), "postMessage to the page");

  std::string json;
  api->evaluate(page, "document.querySelectorAll('a').length * 7", 5);
  check(wait_event("evaluated", "\"id\":5", &json) && json.find("\"result\":14") != std::string::npos, "evaluate");

  // URLs: an ASCII host lowercased, a non-ASCII one through idna_to_ascii, a bad one refused
  api->evaluate(page, "[new URL('https://WWW.Example.COM/a?b=\u00e9').href, new URL('https://b\u00fccher.example/').host,"
                      " (() => { try { new URL('https://b\u00fcch\u00e9r.example/'); return 'parsed'; } catch (e) { return 'refused'; } })()]", 7);
  check(wait_event("evaluated", "\"id\":7", &json) &&
            json.find("\"https://www.example.com/a?b=%C3%A9\",\"xn--bcher-kva.example\",\"refused\"") != std::string::npos,
        "URLs: ASCII hosts lowercased, IDNA from the host, UTF-8 queries");
  if (json.find("refused") == std::string::npos) std::printf("     %s\n", json.c_str());

  api->set_viewport(page, 800, 450);
  check(wait_event("message", "resized 800"), "set_viewport: resize event and innerWidth");

  // the display list: the links' text
  const rnw_webview_frame *frame = nullptr;
  for (int i = 0; i < 100 && !frame; ++i) {
    frame = api->acquire(page);
    if (frame && frame->count == 0) {
      api->release(page, frame);
      frame = nullptr;
    }
    if (!frame) std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  bool text = false;
  if (frame) {
    for (size_t i = 0; i < frame->count; ++i)
      if (frame->ops[i].kind == RNW_WEBVIEW_TEXT && std::string(frame->ops[i].text, frame->ops[i].text_length) == "first")
        text = true;
    check(frame->background[3] == 255, "the frame's background");
    api->release(page, frame);
  }
  check(text, "the display list has the page's text");

  // the remote: down to the first link, the second, the field; OK on the field is typing
  std::this_thread::sleep_for(std::chrono::milliseconds(400));  // the focus list
  check(api->arrow(page, 1) == 1, "arrow down: the first link");
  frame = api->acquire(page);
  check(frame && frame->has_focus && frame->focus.y < 5, "focus on the first link");
  if (frame) api->release(page, frame);
  check(api->arrow(page, 1) == 1, "arrow down: the second link");
  check(api->activate(page) == 0, "OK on a link (not text)");
  check(wait_event("urlChange", "#two"), "the link was followed");
  check(api->arrow(page, 1) == 1, "arrow down: the field");
  check(api->activate(page) == 1, "OK on the field: typing");
  api->type_text(page, "abc");
  api->evaluate(page, "document.getElementById('t').value", 6);
  check(wait_event("evaluated", "\"result\":\"abc\""), "typed into the field");
  // a form's controls by name, as pages reach them (form.q, form.elements.q, namedItem)
  api->evaluate(page, "(() => { const f = document.createElement('form'); f.innerHTML = '<input name=q value=v>'; "
                      "document.body.appendChild(f); return [f.q && f.q.value, f.elements.q === f.q, "
                      "f.elements.namedItem('q') === f.q, typeof f.action, f.nope === undefined]; })()", 8);
  check(wait_event("evaluated", "\"id\":8", &json) && json.find("[\"v\",true,true,\"string\",true]") != std::string::npos,
        "a form's controls by name");
  check(api->arrow(page, 1) == 0, "arrow down past the end: out of the page");

  // back to the app's HTML page from another document: the same markup again, not its URL fetched
  { std::lock_guard<std::mutex> lock(mutex); events.clear(); }
  api->evaluate(page, "location.href = 'about:blank#away'", 11);
  check(wait_event("loadEnd", "about:blank"), "left the app's page");
  api->go_back(page);
  check(wait_event("loadEnd", "example.test/page"), "back: the app's page");
  api->evaluate(page, "document.title", 12);
  check(wait_event("evaluated", "\"result\":\"Test page\""), "back: its own markup, not a fetch of its URL");

  // reload, by the app and by the page: the app's markup again (not a fetch of its base URL), no history
  { std::lock_guard<std::mutex> lock(mutex); events.clear(); }
  api->reload(page);
  check(wait_event("loadEnd", "example.test/page"), "reload: loaded again");
  api->evaluate(page, "document.title + ' ' + history.length", 13);
  check(wait_event("evaluated", "\"result\":\"Test page"), "reload: the app's markup again");
  { std::lock_guard<std::mutex> lock(mutex); events.clear(); }
  api->evaluate(page, "location.reload()", 0);
  check(wait_event("loadEnd", "example.test/page"), "location.reload(): loaded again");
  api->evaluate(page, "document.title", 14);
  check(wait_event("evaluated", "\"result\":\"Test page\""), "location.reload(): the app's markup again");

  // <video controls>: focused by the remote, OK plays it (the runtime's player loads it), the player's
  // state reaches the page as its events, OK again pauses; its picture's place is in the display list
  {
    { std::lock_guard<std::mutex> lock(mutex); events.clear(); media_log.clear(); }
    api->load_html(page, R"HTML(<body style="margin:0"><video id="v" controls src="clip.m3u8" style="width:320px;height:180px"></video>
<script>const v = document.getElementById('v'); for (const t of ['playing', 'pause', 'timeupdate']) v.addEventListener(t, () => ReactNativeWebView.postMessage('video ' + t + ' ' + v.currentTime));</script>)HTML",
                   "https://media.test/watch");
    check(wait_event("loadEnd", "media.test"), "media page loaded");
    bool shown = false;
    for (int i = 0; i < 50 && !shown; ++i) {
      if (const rnw_webview_frame *f = api->acquire(page)) {
        for (size_t k = 0; k < f->count; ++k)
          if (f->ops[k].kind == RNW_WEBVIEW_VIDEO && f->ops[k].box.w == 320) shown = true;
        api->release(page, f);
      }
      if (!shown) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    check(shown, "the video's place in the display list (op VIDEO, with an id)");
    int entered = 0;  // the focus list follows layout a moment later
    for (int i = 0; i < 30 && !entered; ++i) {
      entered = api->enter(page, 1);
      if (!entered) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    check(entered == 1, "the video with controls takes the remote's focus");
    int id = 0;
    check(wait_media("load ", &id) && wait_media("load " + std::to_string(id) + " https://media.test/clip.m3u8 autoplay=0 video=1 referer"),
          "the video's source, to the runtime's player, with the page's Referer");
    api->activate(page);
    check(wait_media("play " + std::to_string(id)), "OK on the video: play");
    rnw_webview_media_state st{RNW_WEBVIEW_MEDIA_PLAYING, 1.5, 60, 1280, 720, 0, nullptr};
    api->media_state(page, id, &st);
    check(wait_event("message", "video playing"), "the player's state: playing, to the page");
    check(wait_event("message", "video timeupdate 1.5"), "the player's position, to the page");
    check(wait_text(page, api, "0:01 / 1:00"), "the controls of the focused video: its time and duration");
    api->activate(page);
    check(wait_media("pause " + std::to_string(id)), "OK again: pause");
    st.phase = RNW_WEBVIEW_MEDIA_PAUSED;
    api->media_state(page, id, &st);
    check(wait_event("message", "video pause"), "paused, to the page");
    api->evaluate(page, "document.getElementById('v').playbackRate = 1.5", 0);
    check(wait_media("rate " + std::to_string(id) + " 1.5"), "playbackRate, to the player");
    api->load_html(page, "<p>gone</p>", "https://media.test/next");
    check(wait_media("unload " + std::to_string(id)), "a new document unloads the page's player");
  }

  // the remote in frames: a button inside an <iframe> (as an embedded player's play button) takes the
  // focus, at the frame's place in the page, and OK clicks it in its own frame
  {
    { std::lock_guard<std::mutex> lock(mutex); events.clear(); }
    api->load_html(page, R"HTML(<body style="margin:0"><iframe style="border:0;margin:100px 0 0 200px;width:400px;height:200px"
srcdoc="<body style='margin:0'><button id=b style='margin:50px 0 0 80px;width:120px;height:40px;box-sizing:border-box;padding:0;border:0' onclick='parent.postMessage(&quot;frame button&quot;, &quot;*&quot;)'>Play</button></body>"></iframe>
<script>addEventListener('message', (e) => ReactNativeWebView.postMessage('got ' + e.data));</script>)HTML",
                   "https://embed.test/page");
    check(wait_event("loadEnd", "embed.test"), "frame page loaded");
    int entered = 0;
    for (int i = 0; i < 30 && !entered; ++i) {
      entered = api->enter(page, 1);
      if (!entered) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    check(entered == 1, "the button inside the frame takes the remote's focus");
    const rnw_webview_frame *f = api->acquire(page);
    // the button, 120x40, at 280,150 in the page: give or take the few pixels by which litehtml still
    // counts the iframe's default border (the frame's page is drawn there too)
    const bool placed = f && f->has_focus && f->focus.x >= 280 && f->focus.x <= 286 && f->focus.y >= 150 &&
                        f->focus.y <= 156 && f->focus.w == 120 && f->focus.h == 40;
    check(placed, "its box: in the button, at the frame's place in the page");
    if (f && !placed)
      std::printf("     focus %d at %.0f,%.0f %.0fx%.0f\n", f->has_focus, f->focus.x, f->focus.y, f->focus.w, f->focus.h);
    if (f) api->release(page, f);
    check(api->activate(page) == 0, "OK on the frame's button");
    check(wait_event("message", "got frame button"), "the click ran in the frame");
  }

  // <audio controls>: its bar with the time, and no video
  // MediaSource: offered for the types the host says it plays, and what the page does with it passed on
  {
    { std::lock_guard<std::mutex> lock(mutex); media_log.clear(); }
    api->load_html(page, R"HTML(<body><video id="v"></video><script>
var ms = new MediaSource(), v = document.getElementById('v');
ReactNativeWebView.postMessage('mse ' + MediaSource.isTypeSupported('video/mp4; codecs="avc1.64001e"') + ' ' +
  MediaSource.isTypeSupported('video/webm; codecs="vp9"'));
v.src = URL.createObjectURL(ms);
ms.addEventListener('sourceopen', function () {
  ms.addSourceBuffer('video/mp4; codecs="avc1.64001e"');
  ms.addSourceBuffer('audio/mp4; codecs="mp4a.40.2"');
  ms.duration = 30;
  ms.endOfStream();
  ReactNativeWebView.postMessage('mse open ' + ms.readyState);
});
</script>)HTML", "https://media.test/mse");
    check(wait_event("message", "mse true false"), "MediaSource.isTypeSupported: the host's answer");
    int id = 0;
    check(wait_media("mse-open ", &id) && wait_media("mse-open " + std::to_string(id) + " video=1"), "MediaSource: a player for it");
    const std::string p = std::to_string(id) + " ";
    check(wait_media("mse-buffer " + p + "0 video/mp4; codecs=\"avc1.64001e\"") && wait_media("mse-buffer " + p + "1 audio/mp4"),
          "its SourceBuffers, with their types");
    check(wait_media("mse-duration " + p + "30") && wait_media("mse-end " + p + "1"), "its duration and end of stream");
  }

  {
    api->load_html(page, "<body style=\"margin:0\"><audio controls src=\"song.mp3\"></audio>", "https://media.test/audio");
    check(wait_text(page, api, "0:00 / --:--", true), "<audio controls>: its bar, with the time, no video");
  }

  // a poster: drawn in the video's box until it plays, then the video's place
  {
    { std::lock_guard<std::mutex> lock(mutex); events.clear(); media_log.clear(); }
    api->load_html(page, R"HTML(<body style="margin:0"><video id="p" src="a.mp4" style="width:320px;height:180px"
poster="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' width='160' height='90'%3E%3Crect width='160' height='90' fill='red'/%3E%3C/svg%3E"></video>)HTML",
                   "https://media.test/poster");
    int id = 0;
    check(wait_media("load ", &id), "poster page: the video's source to the player");
    auto ops = [&](int *images, int *videos) {
      *images = *videos = 0;
      if (const rnw_webview_frame *f = api->acquire(page)) {
        for (size_t k = 0; k < f->count; ++k) {
          if (f->ops[k].kind == RNW_WEBVIEW_IMAGE && f->ops[k].box.w == 320) ++*images;
          if (f->ops[k].kind == RNW_WEBVIEW_VIDEO) ++*videos;
        }
        api->release(page, f);
      }
    };
    int images = 0, videos = 0;
    for (int i = 0; i < 50 && images == 0; ++i) {
      ops(&images, &videos);
      if (!images) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    check(images == 1 && videos == 0, "before it plays: the poster in the video's box, no video");
    rnw_webview_media_state st{RNW_WEBVIEW_MEDIA_PLAYING, 0.5, 60, 1280, 720, 0, nullptr};
    api->media_state(page, id, &st);
    for (int i = 0; i < 50 && videos == 0; ++i) {
      ops(&images, &videos);
      if (!videos) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    check(videos == 1 && images == 0, "playing: the video's place, no poster");
  }

  // over HTTP (server.py): a cookie set by a redirect, sent back, readable by the page; a form POST
  // with the cookie, and the GET after its 303
  if (!server.empty()) {
    api->load_url(page, (server + "/start").c_str(), "X-Test: 1\r\n");
    check(wait_event("message", "cookie seen=yes"), "HTTP: the redirect's cookie, sent and readable");
    check(wait_event("message", "after post ?posted=ok"), "HTTP: form POST with the cookie, then GET after the 303");
  } else {
    std::printf("skip HTTP (no server: run.sh runs one)\n");
  }

  if (failures)
    for (auto &[t, j] : events) std::printf("  event %s %s\n", t.c_str(), j.substr(0, 160).c_str());
  if (failures)
    for (auto &l : media_log) std::printf("  media %s\n", l.c_str());
  api->destroy(page);
  std::printf("%s\n", failures ? "FAILED" : "all passed");
  return failures ? 1 : 0;
}
