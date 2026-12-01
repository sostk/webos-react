// Spatial focus for the TV remote (D-pad), on the UI thread.
//  - focusable views (focusable / hasTVPreferredFocus) are never flattened, so they are in the tree
//  - initial focus: hasTVPreferredFocus, else the top-left focusable
//  - arrows move to the best candidate in that direction (Android FocusFinder-style scoring)
//  - focus/blur/click are delivered through each view's EventEmitter, so Pressable/Touchable*
//    onFocus/onBlur/onPress work unchanged
#pragma once
#include "ViewTree.h"
#include <react/renderer/graphics/Rect.h>
#include <map>
#include <memory>

namespace rnwebos {

enum class FocusDirection { Up, Down, Left, Right };

class FocusEngine {
 public:
  // After every mount: keep focus valid and honour hasTVPreferredFocus.
  void update(const std::map<facebook::react::SurfaceId, std::unique_ptr<ViewTree>>& trees);
  bool move(FocusDirection dir);
  bool activate(); // OK / Enter
  facebook::react::Tag focused() const { return focused_; }
  facebook::react::Rect focusedFrame() const;

 private:
  struct Candidate {
    facebook::react::ShadowView view;
    facebook::react::Rect frame; // absolute, points
    bool preferred;
  };
  void collect(const ViewTree& tree, const HostView& node, facebook::react::Point origin);
  void setFocus(facebook::react::Tag tag);
  const Candidate* find(facebook::react::Tag tag) const;

  std::vector<Candidate> candidates_;
  facebook::react::Tag focused_{-1};
  facebook::react::Tag lastPreferred_{-1};
};

} // namespace rnwebos
