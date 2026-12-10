// <WebView>'s pages (components/webview): the web engine library the app ships (lib/modules/
// liblightwebview.so, from @react-native-webos/webview, opened when the first WebView mounts) runs each
// page on a thread of its own. This draws the display lists it makes with the painter, gives it the
// remote and the pointer, turns its events into react-native-webview's, and provides what the library
// leaves to the runtime (sdk/include/react-native-webos/WebViewEngine.h): fonts, image decoding, HTTP
// and IDNA.
// One CSS pixel is 1.5 points: a full-screen page is 1280 CSS pixels wide, as in LG's browser.
// Everything here runs on the UI thread, except the engine's callbacks (marked in the .cpp).
#pragma once
#include <GLES2/gl2.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>
#include <folly/dynamic.h>
#include <react/renderer/core/ReactPrimitives.h>
#include <react-native-webos/MediaSourcePlayer.h>
#include <react-native-webos/WebViewEngine.h>
#include "GLPainter.h"

namespace facebook::react {
class WebOSWebViewProps;
class WebOSWebViewEventEmitter;
} // namespace facebook::react

namespace rnwebos {

class WebViewRenderer {
 public:
  static constexpr float kPointsPerCssPixel = 1.5f;

  WebViewRenderer();
  ~WebViewRenderer();
  void setAppDir(const std::string& dir) { appDir_ = dir; }
  // The direct player's MediaSource player, if the app has it (else null). Any thread.
  const rnw_msp_api* mediaSource();
  struct MediaCommand; // what a page asks of a player
  void setPointScale(float scale) { pointScale_ = scale; } // drawable pixels per point

  // After a mount: the WebViews mounted, their props and size (points).
  struct Mounted {
    facebook::react::Tag tag;
    const facebook::react::WebOSWebViewProps* props;
    std::shared_ptr<const facebook::react::WebOSWebViewEventEmitter> emitter;
    float width, height;
  };
  void sync(const std::vector<Mounted>& views);
  bool has(facebook::react::Tag tag) const { return views_.count(tag) != 0; }
  void command(facebook::react::Tag tag, const std::string& name, const folly::dynamic& args);
  // Events from the pages to JS; true if a page has something new to draw.
  bool tick();

  // Draws the page in its view, w x h pixels at `model`. clip(x, y, w, h) (screen pixels) / unclip()
  // narrow the painter's clip. focused: the WebView has the remote (the page's focus ring shows).
  void paint(facebook::react::Tag tag, GLPainter& painter, const Mat4& model, float w, float h, float opacity,
             bool focused, const std::function<void(float, float, float, float)>& clip,
             const std::function<void()>& unclip);

  // The remote, while the WebView is focused: an arrow (0 up, 1 down, 2 left, 3 right) moves in the
  // page; false when there is nothing more that way (focus then leaves the WebView).
  bool arrow(facebook::react::Tag tag, int direction);
  // Focus came onto the WebView with that arrow: the page's first element that way is focused.
  void enter(facebook::react::Tag tag, int direction);
  // OK: 0 nothing focused in the page, 1 activated, 2 a text field (editing starts).
  int activate(facebook::react::Tag tag);
  // Editing a text field in the page.
  void typeText(facebook::react::Tag tag, const std::string& utf8);
  void editKey(facebook::react::Tag tag, const char* key);
  // The pointer, in points inside the view.
  void click(facebook::react::Tag tag, float x, float y);
  void scroll(facebook::react::Tag tag, float dx, float dy);
  void hover(facebook::react::Tag tag, float x, float y);

  struct View;   // (the .cpp's)
  struct Player; // a page's <video> or <audio> on one of the TV's players
  struct Font {  // a font handle's face, at a size in CSS pixels
    int face;
    float size;
  };
  // the engine thread's: fonts by handle, the scale text is measured at (pixels per CSS pixel)
  int openFont(const std::string& families, float size, int weight, bool italic, float* ascent, float* descent,
               float* height, float* xHeight);
  Font font(int handle);
  float cssScale() const { return kPointsPerCssPixel * pointScale_; }

 private:
  bool loadLibrary();
  void apply(View& v, const facebook::react::WebOSWebViewProps& p, float width, float height);
  void emit(View& v, const std::string& type, folly::dynamic payload);
  void deliver(View& v, const std::string& type, const std::string& json);
  folly::dynamic navState(const View& v) const;
  void close(View& v);

  // media in pages (UI thread)
  struct Dropped {     // a player left while loading, freed once it has loaded or failed
    int slot;
    std::string windowId;
    std::shared_ptr<void> inbox; // its Player::Inbox
    double deadline;
  };
  void mediaCommand(View& v, const MediaCommand& c);
  void startPlayer(View& v, Player& pl);
  void stopPlayer(Player& pl);
  void report(View& v, const Player& pl);
  void applyVolume(const Player& pl);
  void applyRate(const Player& pl);
  bool mediaEvents(View& v, Player& pl);
  void placeWindow(const Player& pl);
  void keepAwake(bool playing, double now);
  bool mediaSourceState(View& v, Player& pl);
  std::mutex mediaSourceMutex_;
  bool mediaSourceLooked_ = false;
  const rnw_msp_api* mediaSource_ = nullptr;
  std::vector<Dropped> dropped_;
  double nextAwake_ = 0;
  std::string screenSaverTimer_; // under fontMutex_

  std::string appDir_;
  float pointScale_ = 1;
  void* library_ = nullptr;
  const rnw_webview_api* api_ = nullptr;
  bool loadTried_ = false;
  std::unordered_map<facebook::react::Tag, std::unique_ptr<View>> views_;

  std::mutex fontMutex_;
  std::vector<Font> fonts_; // handle - 1
  std::map<std::tuple<std::string, int, int, bool>, int> fontHandles_;
};

} // namespace rnwebos
