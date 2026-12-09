// Plays lottie-react-native's LottieAnimationView: ThorVG (libthorvg.so, packaged into lib/modules/
// for apps that depend on lottie-react-native, opened when the first animation mounts) renders each
// frame in software at the view's size in pixels, into a texture the painter draws like an image.
// Everything here runs on the UI thread; only URL downloads finish on another.
#pragma once
#include <GLES2/gl2.h>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <folly/dynamic.h>
#include <react/renderer/core/ReactPrimitives.h>

namespace facebook::react {
class LottieAnimationViewProps;
class LottieAnimationViewEventEmitter;
} // namespace facebook::react

namespace rnwebos {

class LottieRenderer {
 public:
  LottieRenderer();
  ~LottieRenderer();
  void setAppDir(const std::string& dir) { appDir_ = dir; }

  // After a mount: the LottieAnimationViews now mounted, with their props (applied in order:
  // a new source loads, autoPlay starts it, progress seeks a stopped one).
  struct Mounted {
    facebook::react::Tag tag;
    const facebook::react::LottieAnimationViewProps* props;
    std::shared_ptr<const facebook::react::LottieAnimationViewEventEmitter> emitter;
  };
  void sync(const std::vector<Mounted>& views);
  bool has(facebook::react::Tag tag) const { return views_.count(tag) != 0; }
  void command(facebook::react::Tag tag, const std::string& name, const folly::dynamic& args);

  // Advances the playing animations; true if one shows a new frame (the screen needs drawing).
  bool tick(double now);

  struct Frame {
    GLuint texture = 0;
    float dest[4]{};  // where the animation goes in the view, in pixels (resizeMode)
    uint64_t version = 0;
  };
  // The view's current frame at its size in pixels, rendered if it changed; nullptr if none yet.
  const Frame* frame(facebook::react::Tag tag, int width, int height);

 private:
  struct View;
  bool loadLibrary();
  void load(View& v);
  void finishLoad(View& v, const std::string& json, const std::string& error);
  std::string buildPicture(View& v);
  std::string inlineImages(const View& v, const std::string& json, std::string* error);
  void startPlay(View& v, float from, float to);
  std::string appDir_;
  std::unordered_map<facebook::react::Tag, std::unique_ptr<View>> views_;
  double now_ = 0;
  // URL downloads, finished on the HTTP thread: (tag, load id, body, error)
  struct Download { facebook::react::Tag tag; uint64_t loadId; std::string body, error; };
  std::shared_ptr<std::mutex> downloadsMutex_ = std::make_shared<std::mutex>();
  std::shared_ptr<std::vector<Download>> downloads_ = std::make_shared<std::vector<Download>>();
  uint64_t nextLoadId_ = 0;
};

} // namespace rnwebos
