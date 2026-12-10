// Mounting manager that renders with GLES2. Fabric calls executeMount() on the JS thread; we queue
// the transaction and apply it on the UI (main/GL) thread in drainAndRender(), like Android/iOS do.
#pragma once
#include "../platform/VideoPlane.h"
#include "DialogOverlay.h"
#include "FocusEngine.h"
#include "GLPainter.h"
#include "ImageCache.h"
#include "LottieRenderer.h"
#include "WebViewRenderer.h"
#include "SvgRenderer.h"
#include "ViewTree.h"
#include "../text/TextLayout.h"
#include <react/renderer/uimanager/IMountingManager.h>
#include <react/renderer/components/view/ViewProps.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_set>
#include <react/renderer/graphics/Transform.h>
#include <react/renderer/graphics/Color.h>
#include <unordered_map>
#include <vector>

namespace rnwebos {

enum class CaretMove { Left, Right, Up, Down, Home, End, All };

class GLMountingManager : public facebook::react::IMountingManager {
 public:
  // The TV's memory level (0 normal, 1 medium, 2 low, 3 critical; any thread): each level above
  // normal halves the image texture budget, trimmed on the next pass of the UI loop.
  static void setMemoryPressure(int level);
  using OnMounted = std::function<void(facebook::react::SurfaceId)>;
  explicit GLMountingManager(OnMounted onMounted) : onMounted_(std::move(onMounted)) {
    focus_.setRevealHandler([this](const std::vector<ScrollAncestor>& chain, facebook::react::Rect item) {
      revealInScrollers(chain, item);
    });
    focus_.setSvgShapes([this](facebook::react::Tag svg, facebook::react::Tag e) { return svg_.bounds(svg, e); },
                        [this](facebook::react::Tag svg, facebook::react::Tag e, float fx, float fy) {
                          return svg_.hit(svg, e, fx, fy);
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
  // Where its views are now: a scroll since the last mount moved them.
  FocusEngine& focus() {
    if (focusStale_) updateFocus();
    return focus_;
  }
  ImageCache& images() { return images_; }
  LottieRenderer& lottie() { return lottie_; }
  WebViewRenderer& webviews() { return webviews_; }
  // <WebView> and the remote: an arrow moves in the focused page (false: nothing more that way, focus
  // leaves it); OK activates the page's element (true if the WebView took it); the pointer, in
  // unpanned points (true if a WebView is under it): kind 0 click, 1 wheel (dy points), 2 move.
  bool webArrow(int direction);
  void webEntered(int direction); // after an arrow moved focus: onto a WebView, into its page
  bool webActivate();
  bool webPointer(facebook::react::Point p, int kind, float dy = 0);
  SvgRenderer& svg() { return svg_; }
  GLPainter& painter() { return painter_; }
  // Dev overlay at the top right (frame rate); empty: none. Repaint after changing it.
  void setFpsText(const std::string& text);
  int culledLastFrame() const { return cullCount_; }
  DialogOverlay& dialog() { return dialog_; }
  // Advances scroll animations; returns true while something still moves (keep rendering).
  bool tick(double nowSeconds);
  // Magic Remote wheel: scrolls the innermost ScrollView under the point (points) by dy.
  void scrollAt(facebook::react::Point p, float dy);

  // TextInput editing (UI thread). The keyboard callback raises/dismisses the TV keyboard.
  void setKeyboardHandler(std::function<void(bool show)> h) { keyboard_ = std::move(h); }
  // Audio Guidance: given what to say about each view that takes focus (AudioGuidance.h)
  // (interrupt: stop what is being said first; else queued after it). `on`: whether Audio
  // Guidance is on (live regions are only followed then).
  void setSpeaker(std::function<void(const std::string&, bool interrupt)> s, std::function<bool()> on) {
    speak_ = std::move(s);
    speechOn_ = std::move(on);
  }
  bool beginEditingFocused();             // OK on a focused TextInput; false if it isn't one
  bool isEditing() const { return editing_ >= 0 || webEditing_ >= 0; }
  // BACK while a <Modal> is shown: its onRequestClose (as on Android). False when none is shown.
  bool requestCloseModal();
  float pan() const { return pan_; }      // points the UI is moved up by (pointer input adds it)
  bool hasVideo() const { return !videos_.empty(); }
  void insertText(const std::string& utf8);   // replaces the selection
  void backspace();                           // the selection, else the code point before the caret
  void deleteForward();                       // the selection, else the cluster after the caret
  // Left/Right by cluster (in the line's direction), Up/Down a line (multiline; keeps the
  // column), Home/End of the line, All selects all. extend: Shift, the selection grows.
  void moveCaret(CaretMove move, bool extend);
  // A Magic Remote click at p (unpanned points): in the edited field, the caret goes to the
  // nearest position and true is returned.
  bool placeCaretAt(facebook::react::Point p);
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
  void syncLotties();
  void syncWebViews();
  void syncSvgs();
  void paintSvg(const ViewTree& tree, const HostView& node, const Mat4& model, const float radii[4], float opacity, float scale);
  void paintLottie(const facebook::react::ShadowView& sv, const Mat4& model, const float radii[4], float opacity, float scale);
  // <Modal>: its content is laid out at the screen's size (ModalHostViewState, which the C++
  // platform leaves at 0x0), painted above everything at the screen's origin, and gets onShow.
  void syncModals();
  std::set<facebook::react::Tag> shownModals_;
  std::vector<std::pair<const ViewTree*, const HostView*>> modalsToPaint_; // during render()
  std::vector<facebook::react::ShadowView> paintedModals_;                 // the last frame's, bottom to top
  void beginEditing(facebook::react::Tag tag);
  void emitChange(facebook::react::Tag tag);
  void paintParagraph(const facebook::react::ShadowView& sv, const Mat4& model, float opacity, float scale);
  void paint(const ViewTree& tree, const HostView& node, const Mat4& parent, float opacity, float scale);
  // A view's box in CSS order: outer shadows, background colour, gradients, inset shadows, border.
  // elevation: Android's (View only; WebOSViewProps), drawn as its shadows
  void paintBox(const facebook::react::ViewProps& props, const Mat4& model, const BoxStyle& box, float scale,
                float elevation = 0);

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
  // rounded: rect (x, y, w, h) and radii of a rounded clip, framebuffer pixels (null: rectangular)
  void pushClip(float x, float y, float w, float h, const float* rounded = nullptr);
  void popClip();
  void applyClip(); // the top of clipStack_ to the painter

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
  struct ClipRect { float x, y, w, h; float round[8]{0, 0, -1, -1, 0, 0, 0, 0}; }; // round: innermost rounded clip
  std::vector<ClipRect> clipStack_;
  double lastTick_{0};
  struct Editor {
    std::string text;
    int eventCount = 0;
    bool initialized = false;
    // selection, code point indices: anchor stays, caret moves (equal: no selection)
    int anchor = 0, caret = 0;
    bool selectionFromJS = false; // set by JS before editing: kept when editing begins
    int sentStart = -1, sentEnd = -1; // last onSelectionChange (UTF-16)
    float goalX = -1;                 // Up/Down: the column to keep (line coordinates)
    // from its last paint: the layout (text + caret sentinel), each line's x offset, and where
    // the content box is (unpanned points), for caret moves and pointer hits
    TextLayoutResult layout;
    std::vector<float> lineDx;
    float originX = 0, originY = 0, boxW = 0, boxH = 0, boxX = 0, boxY = 0;
    bool laidOut = false;
    std::string laidText; // the text `layout` is of; another (edited since): laid out again
    float contentW = 0, scale = 1;
  };
  // ed's layout, brought up to date if its text changed since it was painted (keys and text
  // arrive in one batch before a frame)
  void refreshEditorLayout(facebook::react::Tag tag, Editor& ed);
  void setSelection(facebook::react::Tag tag, int anchor, int caret); // clamps, repaints, emits
  void replaceSelection(const std::string& utf8);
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
  std::function<void(const std::string&, bool)> speak_;
  std::function<bool()> speechOn_;
  std::unordered_map<facebook::react::Tag, std::string> liveText_; // live regions' text when last seen
  void speakLiveRegions();
  facebook::react::Tag spokenFocus_{-1}; // the focused view last described to speak_
  std::string spokenState_;              // its state words then (stateForSpeech)
  std::string spokenContent_; // its text and value when last said
  bool mountedSinceSpeech_ = false;
  long spokenDialog_{-1};                // the dialog state last described (DialogOverlay::speechKey)
  void speakFocus();
  OnMounted onMounted_;
  std::mutex mutex_;
  std::vector<Pending> pending_;
  struct Command { facebook::react::Tag tag; std::string name; folly::dynamic args; };
  std::vector<Command> pendingCommands_;
  std::map<facebook::react::SurfaceId, std::unique_ptr<ViewTree>> trees_; // UI thread only
  GLPainter painter_;
  void updateFocus() {
    focusStale_ = false; // (first: focusing a view may scroll it into view, which moves them again)
    focus_.update(trees_, targetOffsets());
  }
  FocusEngine focus_;
  bool focusStale_ = false; // a scroll target changed since focus_ looked
  ImageCache images_;
  LottieRenderer lottie_;
  WebViewRenderer webviews_;
  facebook::react::Tag webEditing_{-1}; // a WebView whose page has a text field typed into
  // CSS filter: the composed colour matrices of the views being painted (innermost last)
  std::vector<std::array<float, 20>> filterStack_;
  friend struct FilterScope;
  SvgRenderer svg_;
  bool svgShapesChanged_ = false;
  DialogOverlay dialog_;
  std::unordered_map<facebook::react::Tag, std::string> imageEventsSent_; // tag -> uri reported
  // Reanimated's exiting animations (compat/react-native-reanimated.js): a view marked with the
  // rnwExiting command stays on screen when React removes it, as a ghost: its subtree as last
  // mounted, painted at its old place among its parent's children, animated by direct props
  // (rnwGhost commands) until JS sends rnwGhostDone for each marked view in it (or goes quiet).
  struct Ghost {
    std::unique_ptr<ViewTree> tree;
    facebook::react::SurfaceId surface;
    facebook::react::Tag root, parent;
    size_t index;
    std::unordered_set<facebook::react::Tag> waiting; // marked views still animating
    double deadline;                                   // dropped if JS sends nothing until then
  };
  std::unordered_set<facebook::react::Tag> exiting_;
  std::vector<Ghost> ghosts_;
  void captureGhosts(facebook::react::SurfaceId surface, const ViewTree& tree,
                     const facebook::react::ShadowViewMutationList& mutations);
  void dropGhost(size_t i);
  void paintGhosts(facebook::react::Tag parent, size_t index, bool andAfter, const Mat4& model, float opacity, float scale);
};

} // namespace rnwebos
