// Spatial focus for the TV remote (D-pad), on the UI thread.
//  - focusable views (focusable / hasTVPreferredFocus) are never flattened, so they are in the tree
//  - initial focus: hasTVPreferredFocus, else the top-left focusable
//  - arrows move to the best candidate in that direction (Android FocusFinder-style scoring)
//  - focus/blur/click are delivered through each view's EventEmitter, so Pressable/Touchable*
//    onFocus/onBlur/onPress work unchanged
#pragma once
#include "ViewTree.h"
#include <react/renderer/graphics/Rect.h>
#include <functional>
#include <map>
#include <unordered_map>
#include <memory>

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

class FocusEngine {
 public:
  // After every mount: keep focus valid and honour hasTVPreferredFocus.
  void update(const std::map<facebook::react::SurfaceId, std::unique_ptr<ViewTree>>& trees,
              const ScrollOffsets& offsets);
  void setRevealHandler(RevealRequest r) { reveal_ = std::move(r); }
  bool move(FocusDirection dir);
  bool activate(); // OK / Enter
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
  };
  void collect(const ViewTree& tree, const HostView& node, facebook::react::Point origin,
               std::vector<ScrollAncestor>& scrollers, const ScrollOffsets& offsets, int modal);
  void setFocus(facebook::react::Tag tag);
  const Candidate* find(facebook::react::Tag tag) const;

  std::vector<Candidate> candidates_;
  facebook::react::Tag focused_{-1};
  facebook::react::Tag lastPreferred_{-1};
  int modalCount_ = 0;
  int topLayer_ = 0; // the highest shown layer (a <Modal>, a later surface): only its views take focus
  bool inModal_ = false;
  facebook::react::Tag focusBeforeModal_{-1}; // given back when the modal closes
  RevealRequest reveal_;
};

} // namespace rnwebos
