// Mounting manager that renders with GLES2. Fabric calls executeMount() on the JS thread; we queue
// the transaction and apply it on the UI (main/GL) thread in drainAndRender(), like Android/iOS do.
#pragma once
#include "../platform/VideoPlane.h"
#include "DialogOverlay.h"
#include "FocusEngine.h"
#include "GLPainter.h"
#include "ImageCache.h"
#include "ViewTree.h"
#include "../text/TextLayout.h"
#include <react/renderer/uimanager/IMountingManager.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <react/renderer/graphics/Transform.h>
#include <react/renderer/graphics/Color.h>
#include <unordered_map>
#include <vector>

namespace rnwebos {

class GLMountingManager : public facebook::react::IMountingManager {
 public:
  using OnMounted = std::function<void(facebook::react::SurfaceId)>;
  explicit GLMountingManager(OnMounted onMounted) : onMounted_(std::move(onMounted)) {
    focus_.setRevealHandler([this](const std::vector<ScrollAncestor>& chain, facebook::react::Rect item) {
      revealInScrollers(chain, item);
    });
  }

  // IMountingManager (any thread)
  void executeMount(facebook::react::SurfaceId surfaceId,
                    facebook::react::MountingTransaction&& transaction) override;
  void dispatchCommand(const facebook::react::ShadowView& view, const std::string& name,
                       const folly::dynamic& args) override;
  facebook::react::ComponentRegistryFactory getComponentRegistryFactory() override;
  // Native-driver Animated (and setNativeProps-style updates) write props straight to the view.
  void synchronouslyUpdateViewOnUIThread(facebook::react::Tag tag, const folly::dynamic& props) override;

  // UI thread
  bool initGL();
  // Applies pending transactions; returns true if anything changed (needs a repaint).
  bool drainPending();
  // Paints the trees; false if the frame is the same as the last one (nothing to present).
  bool render(int fbWidth, int fbHeight, float scale);
  FocusEngine& focus() { return focus_; }
  ImageCache& images() { return images_; }
  GLPainter& painter() { return painter_; }
  // Dev overlay at the top right (frame rate); empty: none. Repaint after changing it.
  void setFpsText(const std::string& text);
  int culledLastFrame() const { return cullCount_; }
  DialogOverlay& dialog() { return dialog_; }
  // Advances scroll animations; returns true while something still moves (keep rendering).
  bool tick(double nowSeconds);
  // Magic Remote wheel: scrolls the innermost ScrollView under the point (points) by dy.
  void scrollAt(facebook::react::Point p, float dy);
  void refocusAfterScroll() { focus_.update(trees_, targetOffsets()); }

  // TextInput editing (UI thread). The keyboard callback raises/dismisses the TV keyboard.
  void setKeyboardHandler(std::function<void(bool show)> h) { keyboard_ = std::move(h); }
  bool beginEditingFocused();             // OK on a focused TextInput; false if it isn't one
  bool isEditing() const { return editing_ >= 0; }
  float pan() const { return pan_; }      // points the UI is moved up by (pointer input adds it)
  bool hasVideo() const { return !videos_.empty(); }
  void insertText(const std::string& utf8);
  void backspace();
  void enter();                           // Enter while editing: newline, submit or submit + end (submitBehavior)
  void endEditing(bool submit);

 private:
  struct Pending {
    facebook::react::SurfaceId surfaceId;
    facebook::react::ShadowViewMutationList mutations;
  };
  void paintImage(const facebook::react::ShadowView& sv, const Mat4& model, const float radii[4], float opacity, float scale);
  void paintTextInput(const facebook::react::ShadowView& sv, const Mat4& model, float opacity, float scale);
  const HostView* findView(facebook::react::Tag tag) const;
  void syncEditors();
  void syncVideos();
  void beginEditing(facebook::react::Tag tag);
  void emitChange(facebook::react::Tag tag);
  void paintParagraph(const facebook::react::ShadowView& sv, const Mat4& model, float opacity, float scale);
  void paint(const ViewTree& tree, const HostView& node, const Mat4& parent, float opacity, float scale);

  // Paragraph layouts by Text view, reused while its state (text + attributes), width and scale
  // are the same: laying text out (shaping, bidi, wrapping) was ~40% of a frame. The state is held
  // so its address can't be reused by a new one. Entries unused for a while are dropped.
  struct CachedLayout {
    std::shared_ptr<const facebook::react::State> state;
    float width = 0, scale = 0;
    TextLayoutResult layout;
    uint64_t usedFrame = 0;
  };
  std::unordered_map<facebook::react::Tag, CachedLayout> layouts_;
  uint64_t frameNo_ = 0;
  std::string fpsText_;
  std::optional<TextLayoutResult> fpsLayout_;
  void paintFps(float scale);
  int fbWidth_ = 1920, fbHeight_ = 1080;
  int cullCount_ = 0; // views skipped by the last frame (outside the clip)
  bool outsideClip(const Mat4& model, float w, float h, float margin = 0) const;
  static size_t imageBudget();
  const TextLayoutResult& paragraphLayout(const facebook::react::ShadowView& sv, float width, float scale);

  struct Scroller {
    facebook::react::ShadowView view;
    facebook::react::Point offset, target;
    facebook::react::Size viewport, content;
  };
  void refreshScrollers();
  void collectScrollers(const ViewTree& tree, const HostView& node, std::unordered_map<facebook::react::Tag, bool>& seen);
  void revealInScrollers(const std::vector<ScrollAncestor>& chain, facebook::react::Rect item);
  void setScrollTarget(Scroller& s, facebook::react::Point target, bool animated);
  void emitScroll(const Scroller& s);
  ScrollOffsets targetOffsets() const;
  void pushClip(float x, float y, float w, float h);
  void popClip();

  std::unordered_map<facebook::react::Tag, Scroller> scrollers_;
  struct DirectProps {
    std::optional<float> opacity;
    std::optional<facebook::react::Transform> transform;
    std::optional<facebook::react::SharedColor> backgroundColor;
  };
  std::mutex directMutex_;
  std::unordered_map<facebook::react::Tag, folly::dynamic> directRaw_;   // merged, any thread
  std::unordered_map<facebook::react::Tag, DirectProps> direct_;          // parsed, UI thread
  void parseDirectProps();
  struct ClipRect { float x, y, w, h; };
  std::vector<ClipRect> clipStack_;
  double lastTick_{0};
  struct Editor {
    std::string text;
    int eventCount = 0;
    bool initialized = false;
  };
  std::unordered_map<facebook::react::Tag, Editor> editors_;
  struct VideoSurface;
  void placeVideo(const VideoSurface& v);
  struct VideoSurface {
    std::string windowId;
    int srcW = 0, srcH = 0;              // video size (0 = unknown: not placed yet)
    int mediaSlot = -1;                  // NDL player shown here
    VideoPlane::Fit fit = VideoPlane::Fit::Contain; // resizeMode
    int x = -1, y = -1, w = -1, h = -1;  // last rect given to the video plane
    std::vector<double> replaceAt;       // re-place times (see GLMountingManager::tick)
  };
  std::unordered_map<facebook::react::Tag, VideoSurface> videos_;
  facebook::react::Tag editing_{-1};
  double caretEpoch_{0};
  bool caretOn_{true};
  bool editorDirty_{false}; // text/caret changed outside a mount: repaint
  // The UI is panned up while an input is edited so the TV keyboard panel (the bottom of the
  // screen) doesn't cover it, like Android's adjustPan. Points; eased towards the target.
  float pan_{0}, panTarget_{0};
  std::function<void(bool)> keyboard_;
  OnMounted onMounted_;
  std::mutex mutex_;
  std::vector<Pending> pending_;
  struct Command { facebook::react::Tag tag; std::string name; folly::dynamic args; };
  std::vector<Command> pendingCommands_;
  std::map<facebook::react::SurfaceId, std::unique_ptr<ViewTree>> trees_; // UI thread only
  GLPainter painter_;
  FocusEngine focus_;
  ImageCache images_;
  DialogOverlay dialog_;
  std::unordered_map<facebook::react::Tag, std::string> imageEventsSent_; // tag -> uri reported
};

} // namespace rnwebos
