// SPDX-License-Identifier: MIT
// The web engine behind <WebView>: the contract between the runtime, which draws a page and gives it the
// remote, and the library that runs it (lib/modules/liblightwebview.so, from @react-native-webos/webview,
// built on Lightwebview). The runtime opens the library the first time a WebView mounts, so apps without
// one don't carry the engine.
//
// Plain C, so the two sides need not share a C++ ABI. The runtime looks up rnw_webview_engine() and
// refuses a table whose abi is not RNW_WEBVIEW_ABI.
//
// Threads: each page runs on a thread of its own in the library (the engine thread). The functions of
// rnw_webview_api may be called from any thread; they queue work for that thread, except those marked
// "now". The host's callbacks come on the engine thread, except where noted.
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RNW_WEBVIEW_ABI 3

typedef struct rnw_webview rnw_webview;  // one page

typedef struct {
  float x, y, w, h;
} rnw_webview_box;

// An HTTP request the page makes (its document, scripts, styles, images, fetch, XHR, media segments).
typedef struct {
  const char* method;
  const char* url;
  const char* headers;  // "Name: value\r\n" lines (with the page's Cookie header: the runtime adds none)
  const char* body;
  size_t body_length;
  long timeout_ms;
  const char* user_agent;
  // what comes back, in order: each header line of the response as received (the status line too),
  // then its body in parts; cancelled: stop now
  void* context;
  void (*on_header)(void* context, const char* line, size_t length);
  void (*on_body)(void* context, const char* data, size_t length);
  int (*cancelled)(void* context);
} rnw_webview_request;

// What a page asks of its media players: the TV plays the <video> and <audio> elements' media (by URL:
// files, HLS, DASH; or a MediaSource, when host->mse_supported says yes to a type), and reports back
// with media_state. Play, pause, seek, volume, rate and unload are the same for both.
enum {
  RNW_WEBVIEW_MEDIA_LOAD = 0,    // url, headers, video, autoplay: a source (or a new one) for player `id`
  RNW_WEBVIEW_MEDIA_PLAY = 1,
  RNW_WEBVIEW_MEDIA_PAUSE = 2,
  RNW_WEBVIEW_MEDIA_SEEK = 3,    // to `seconds`
  RNW_WEBVIEW_MEDIA_VOLUME = 4,  // volume (0-1), muted
  RNW_WEBVIEW_MEDIA_UNLOAD = 5,  // its element or document went away
  RNW_WEBVIEW_MEDIA_RATE = 6,    // playbackRate: rate
  // MediaSource: player `id` plays what the page appends (video, autoplay), instead of a URL
  RNW_WEBVIEW_MEDIA_MSE_OPEN = 7,
  RNW_WEBVIEW_MEDIA_MSE_BUFFER = 8,    // a SourceBuffer, numbered `buffer` from 0, of type url ("video/mp4; codecs=...")
  RNW_WEBVIEW_MEDIA_MSE_APPEND = 9,    // to `buffer`, one whole segment: init (1) or media from seconds to end
  RNW_WEBVIEW_MEDIA_MSE_REMOVE = 10,   // from `buffer`, media within [seconds, end)
  RNW_WEBVIEW_MEDIA_MSE_DURATION = 11, // seconds
  RNW_WEBVIEW_MEDIA_MSE_END = 12,      // endOfStream (ended 1), or more is coming after all (ended 0)
};

typedef struct {
  int command;
  int id;             // the element's player, unique within the page
  const char* url;
  const char* headers;  // "Name: value\r\n" lines as the page's own requests carry them (Referer, User-Agent, Cookie)
  int video;          // 1 <video>, 0 <audio>
  int autoplay;       // start once it can
  double seconds;
  double volume;
  int muted;
  double rate;
  int buffer;
  int init;
  double end;
  const uint8_t* bytes;  // MSE_APPEND: the segment, `length` bytes
  size_t length;
  int ended;
} rnw_webview_media;

// What a player reports (media_state), as the page's element events come from it.
enum {
  RNW_WEBVIEW_MEDIA_IDLE = 0,
  RNW_WEBVIEW_MEDIA_OPENING = 1,
  RNW_WEBVIEW_MEDIA_READY = 2,
  RNW_WEBVIEW_MEDIA_PLAYING = 3,
  RNW_WEBVIEW_MEDIA_PAUSED = 4,
  RNW_WEBVIEW_MEDIA_SEEKING = 5,
  RNW_WEBVIEW_MEDIA_ENDED = 6,
  RNW_WEBVIEW_MEDIA_ERROR = 7,
};

typedef struct {
  int phase;
  double position;  // seconds
  double duration;  // seconds; NAN unknown, INFINITY live
  int video_width, video_height;
  int buffering;
  const char* error;  // with RNW_WEBVIEW_MEDIA_ERROR (copied)
} rnw_webview_media_state;

// What the runtime provides to a page.
typedef struct {
  void* user;
  // Fonts: a handle (> 0) for a CSS font-family list at a size in CSS pixels, a weight (100-900) and a
  // style, with its metrics in CSS pixels; and a text's advance in that font. Engine thread.
  int (*font_open)(void* user, const char* families, float size, int weight, int italic, float* ascent,
                   float* descent, float* height, float* x_height);
  float (*font_width)(void* user, int font, const char* utf8, size_t length);
  // Images: decodes bytes to straight-alpha RGBA in a buffer from malloc (the library frees it), or
  // returns 0. Network threads, several at once.
  int (*image_decode)(void* user, const uint8_t* bytes, size_t length, int* width, int* height, uint8_t** rgba);
  // The page has something new to show (a frame, a focus move, a scroll). Any thread.
  void (*invalidate)(void* user);
  // A page event, as JSON (react-native-webview's nativeEvent fields):
  //   loadStart {url}   loadEnd {url, error}   urlChange {url}   title {title}   message {data}
  //   evaluated {id, result}   console {level, text}   history {canGoBack}
  void (*event)(void* user, const char* type, const char* json);
  // The page itself asks to navigate its main document (a link, a form, location): 0 cancels it.
  int (*should_navigate)(void* user, const char* url);
  // A domain name with non-ASCII characters to its ASCII form (UTS #46 ToASCII: "bücher.de" to
  // "xn--bcher-kva.de") in out (capacity out_size); returns its length, or -1 if it is not a valid
  // name. The TV's ICU does this for the runtime. Any thread; user is NULL (not a page's).
  int (*idna_to_ascii)(void* user, const char* utf8, size_t length, char* out, size_t out_size);
  // Makes one request with the runtime's HTTP (the TV's libcurl, as fetch() does), without following
  // redirects (the page follows them, with its cookies for each) and without the app's cookie jar (the
  // page keeps its own). Returns the status (0: no response, error says why). Network threads, several
  // at once; user is NULL (not a page's).
  long (*http)(void* user, const rnw_webview_request* request, char* error, size_t error_size);
  // A media command (the struct and its strings live for the call). Engine thread.
  void (*media)(void* user, const rnw_webview_media* command);
  // Whether a MediaSource of this type plays (MediaSource.isTypeSupported); 0 for all: the page gets no
  // MediaSource. Engine thread.
  int (*mse_supported)(void* user, const char* mime);
} rnw_webview_host;

// One drawing operation, in document coordinates (CSS pixels).
enum {
  RNW_WEBVIEW_FILL = 0,    // box, colour, radius
  RNW_WEBVIEW_BORDER = 1,  // box outline: width, colour, radius
  RNW_WEBVIEW_TEXT = 2,    // text in font at box.x, baseline box.y; box.w is its advance
  RNW_WEBVIEW_IMAGE = 3,   // image scaled into box
  RNW_WEBVIEW_VIDEO = 4,   // where media element `media` (its player id) shows
};

typedef struct {
  uint8_t kind;
  uint8_t r, g, b, a;
  uint8_t clipped;  // draw only inside clip
  rnw_webview_box box;
  rnw_webview_box clip;
  float radius, width;
  int font;
  const char* text;  // UTF-8, `text_length` bytes (not terminated)
  uint32_t text_length;
  // an image: its pixels (RGBA, width*height*4), the same for as long as `image_id` names it; image_id
  // is never reused for other pixels
  const uint8_t* rgba;
  int image_width, image_height;
  uint64_t image_id;
  int media;
} rnw_webview_op;

// What to draw, held from acquire to release (its pointers stay valid until then).
typedef struct {
  const rnw_webview_op* ops;
  size_t count;
  float width, height;   // the document's size
  float scroll_x, scroll_y;
  uint8_t background[4]; // RGBA
  uint64_t version;      // changes with the ops
  // the element the remote focuses, in viewport coordinates (has_focus 0: none)
  int has_focus;
  rnw_webview_box focus;
  int cursor;  // under the pointer (hover): 0 nothing, 1 a link, 2 text
} rnw_webview_frame;

// A page's settings (strings are copied; NULL or "" for the defaults).
typedef struct {
  const char* user_agent;
  const char* data_dir;  // where cookies and localStorage are kept ("": nothing is kept)
  int width, height;     // the viewport, CSS pixels
  int cookies;           // accept cookies
  int storage;           // localStorage and sessionStorage
  const char* block;     // a regular expression: requests whose URL matches are not made
} rnw_webview_config;

typedef struct {
  uint32_t abi;  // RNW_WEBVIEW_ABI
  // A page. The host struct is copied. NULL if it cannot start.
  rnw_webview* (*create)(const rnw_webview_host* host, const rnw_webview_config* config);
  // Stops the engine thread and frees the page; no callback comes after it returns. Not on the engine
  // thread (a callback).
  void (*destroy)(rnw_webview* page);

  // Loads: a URL with extra request headers ("Name: value" lines, or NULL); markup as if base_url
  // served it.
  void (*load_url)(rnw_webview* page, const char* url, const char* headers);
  void (*load_html)(rnw_webview* page, const char* html, const char* base_url);
  void (*reload)(rnw_webview* page);
  void (*go_back)(rnw_webview* page);
  void (*stop)(rnw_webview* page);
  // Script in the main document; its value comes back as an "evaluated" event with this id (JSON, or
  // a string starting "Error:"). id 0: no event.
  void (*evaluate)(rnw_webview* page, const char* script, int id);
  // Script run in each main document as it loads (before its own scripts: before = 1), until replaced.
  void (*set_injected)(rnw_webview* page, const char* script, int before);
  // A "message" event (data: text) to window.ReactNativeWebView and lwvHost in the page.
  void (*post_message)(rnw_webview* page, const char* text);

  // The view's size in CSS pixels.
  void (*set_viewport)(rnw_webview* page, int width, int height);

  // Remote control. Now: an arrow (0 up, 1 down, 2 left, 3 right) moves the page's focus or scrolls;
  // returns 0 when there is nothing more that way (the runtime then moves focus out of the WebView).
  int (*arrow)(rnw_webview* page, int direction);
  // Now: focus comes into the WebView with an arrow: the page focuses its first element that way on
  // screen (from the edge it came in by, in reading order), without scrolling. 0: none on screen.
  int (*enter)(rnw_webview* page, int direction);
  // Now: OK on the focused element. Returns 1 when it is a text field (the runtime then starts editing).
  int (*activate)(rnw_webview* page);
  // Editing the focused text field: text typed, a key ("Backspace", "Delete", "ArrowLeft",
  // "ArrowRight", "Home", "End", "Enter").
  void (*type_text)(rnw_webview* page, const char* utf8);
  void (*edit_key)(rnw_webview* page, const char* key);
  // The pointer, in viewport CSS pixels: a click, a scroll, and where it is (the frame's cursor then
  // says what is under it).
  void (*click)(rnw_webview* page, float x, float y);
  void (*scroll_by)(rnw_webview* page, float dx, float dy);
  void (*hover)(rnw_webview* page, float x, float y);

  // Now: the newest frame, or NULL before the first. Every acquire needs its release.
  const rnw_webview_frame* (*acquire)(rnw_webview* page);
  void (*release)(rnw_webview* page, const rnw_webview_frame* frame);

  // What player `id` is doing (host->media's players). Any thread.
  void (*media_state)(rnw_webview* page, int id, const rnw_webview_media_state* state);
} rnw_webview_api;

// Exported by the library.
const rnw_webview_api* rnw_webview_engine(void);

#ifdef __cplusplus
}
#endif
