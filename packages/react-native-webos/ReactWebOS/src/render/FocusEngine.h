// Spatial focus for the TV remote (D-pad), on the UI thread.
//  - focusable views (focusable / hasTVPreferredFocus) are never flattened, so they are in the tree
//  - initial focus: hasTVPreferredFocus, else the top-left focusable. A preferred view takes focus
//    when it is mounted (or the prop turns on), not each time it shows again
//  - when the focused view goes (unmounted, hidden, a screen popped), focus returns to the view
//    focused most recently that is still there, as on Android TV and tvOS
//  - arrows move to the best candidate in that direction (Android FocusFinder-style scoring)
//  - focus/blur/click are delivered through each view's EventEmitter, so Pressable/Touchable*
//    onFocus/onBlur/onPress work unchanged
//  - nextFocusUp/Down/Left/Right (a view's tag) override the search from the focused view
//  - focus guides (react-native-webos TVFocusGuideView, react-native-tvos semantics): entering
//    one sends focus to its destinations, or (autoFocus) back to the child focused last; trapFocus*
//    keeps focus inside in that direction; a disabled guide's views take no focus
#pragma once
#include "ViewTree.h"
#include <react/renderer/graphics/Rect.h>
#include <functional>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <optional>

namespace rnwebos {

enum class FocusDirection { Up, Down, Left, Right };

// A ScrollView between the root and a focusable view.
struct ScrollAncestor {
  facebook::react::Tag tag;
  facebook::react::Rect viewport;  // absolute, points
  facebook::react::Point offset;   // current content offset
};

using ScrollOffsets = std::unordered_map<facebook::react::Tag, facebook::react::Point>;
// Asked to bring `item` (absolute rect) into view inside each ancestor, innermost first.
using RevealRequest = std::function<void(const std::vector<ScrollAncestor>&, facebook::react::Rect item)>;
// A pressable element in an <svg> (react-native-svg onPress): its bounds as fractions of the
// <svg> view (nullopt: not drawn), and whether a point (fractions) is on its shape.
using SvgBounds = std::function<std::optional<facebook::react::Rect>(facebook::react::Tag svg, facebook::react::Tag element)>;
using SvgHit = std::function<bool(facebook::react::Tag svg, facebook::react::Tag element, float fx, float fy)>;

class FocusEngine {
 public:
  // After every mount: keep focus valid and honour hasTVPreferredFocus.
  void update(const std::map<facebook::react::SurfaceId, std::unique_ptr<ViewTree>>& trees,
              const ScrollOffsets& offsets);
  void setRevealHandler(RevealRequest r) { reveal_ = std::move(r); }
  void setSvgShapes(SvgBounds bounds, SvgHit hit) { svgBounds_ = std::move(bounds); svgHit_ = std::move(hit); }
  bool move(FocusDirection dir);
  bool activate(); // OK / Enter
  // react-native-tvos's press events: its Pressability takes a TV press from 'pressIn' (OK
  // down) and 'pressOut' (OK up; onPress, or onLongPress if held), and ignores the click.
  // Stock React Native registers neither, and they go nowhere there.
  void pressIn();
  void pressOut();
  void forgetPress() { pressed_ = -1; } // the window lost focus: OK's up will not come
  // react-native-tvos's ref.requestTVFocus(): focus the view, or the first focusable inside it
  // (in tree order). Returns false if neither can take focus.
  bool requestFocus(facebook::react::Tag tag);
  // Magic Remote: focus the innermost focusable under an absolute point (points). Returns true if one was hit.
  bool focusAt(facebook::react::Point p);
  facebook::react::Tag focused() const { return focused_; }
  facebook::react::Rect focusedFrame() const;

 private:
  struct Candidate {
    facebook::react::ShadowView view;
    facebook::react::Rect frame; // absolute, points
    bool preferred;
    std::vector<ScrollAncestor> scrollers;
    int modal; // the <Modal> it is in (numbered in tree order, 0: none)
    std::vector<facebook::react::Tag> ancestors; // root first
    std::vector<int> guides;                     // indices into guides_, outermost first
    facebook::react::Tag svg = -1;               // an element in this <svg> view
    facebook::react::Rect svgFrame;              // that view (absolute, points)
  };
  struct Guide {
    facebook::react::Tag tag;
    facebook::react::Rect frame; // absolute, points
    std::vector<int> destinations;
    bool autoFocus;
    bool trap[4]; // FocusDirection order
    int modal;
    std::vector<int> outer; // the guides around this one (indices into guides_)
  };
  // the walk's state on the way down
  struct Walk {
    std::vector<ScrollAncestor> scrollers;
    std::vector<facebook::react::Tag> ancestors;
    std::vector<int> guides;
    facebook::react::Tag svg = -1; // the <svg> view the walk is in
    facebook::react::Rect svgFrame;
  };
  void collect(const ViewTree& tree, const HostView& node, facebook::react::Point origin, Walk& walk,
               const ScrollOffsets& offsets, int modal);
  const Candidate* resolve(facebook::react::Tag tag, int depth = 0) const; // a view, or the first focusable in it
  const Candidate* enter(const Guide& g, int depth = 0) const; // where focus goes into a guide (null: no redirect)
  const Candidate* firstIn(facebook::react::Tag tag) const;
  bool inside(const Candidate& c, int guide) const;
  void setFocus(facebook::react::Tag tag);
  void reveal(const Candidate& c);
  const Candidate* find(facebook::react::Tag tag) const;

  std::vector<Candidate> candidates_;
  std::vector<Guide> guides_;
  std::unordered_map<facebook::react::Tag, facebook::react::Tag> guideLast_; // guide -> child focused last
  facebook::react::Tag focused_{-1};
  facebook::react::Tag pressed_{-1}; // the view OK went down on
  facebook::react::SharedEventEmitter focusedEmitter_; // blurred even if its view is hidden or gone by then
  std::unordered_set<facebook::react::Tag> preferredSeen_; // mounted views whose hasTVPreferredFocus was honoured
  std::vector<facebook::react::Tag> history_;              // views focused, oldest first (bounded)
  int modalCount_ = 0;
  int topLayer_ = 0; // the highest shown layer (a <Modal>, a later surface): only its views take focus
  bool inModal_ = false;
  facebook::react::Tag focusBeforeModal_{-1}; // given back when the modal closes
  RevealRequest reveal_;
  facebook::react::Tag revealLater_{-1}; // focused while a scroller around it had no size yet: revealed once laid out
  SvgBounds svgBounds_;
  SvgHit svgHit_;
};

} // namespace rnwebos
