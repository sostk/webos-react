#include "FocusEngine.h"
#include <react/renderer/components/view/ViewEventEmitter.h>
#include <react/renderer/components/view/ViewProps.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <limits>

using namespace facebook::react;

namespace rnwebos {

void FocusEngine::collect(const ViewTree& tree, const HostView& node, Point origin,
                          std::vector<ScrollAncestor>& scrollers, const ScrollOffsets& offsets, int modal) {
  const auto& sv = node.view;
  if (sv.componentName && std::strcmp(sv.componentName, "ModalHostView") == 0) {
    // a <Modal>'s content is on screen from the origin, above everything (as it is painted)
    int id = ++modalCount_;
    topLayer_ = id;
    std::vector<ScrollAncestor> none;
    for (Tag c : node.children)
      if (const HostView* ch = tree.find(c)) collect(tree, *ch, {0, 0}, none, offsets, id);
    return;
  }
  Point o{origin.x + sv.layoutMetrics.frame.origin.x, origin.y + sv.layoutMetrics.frame.origin.y};
  if (sv.props) {
    const auto& p = static_cast<const ViewProps&>(*sv.props);
    if (p.opacity <= 0) return;
    if ((p.focusable || p.hasTVPreferredFocus) && sv.eventEmitter)
      candidates_.push_back({sv, {o, sv.layoutMetrics.frame.size}, p.hasTVPreferredFocus, scrollers, modal});
  }
  Point childOrigin = o;
  bool isScroller = false;
  if (auto it = offsets.find(sv.tag); it != offsets.end()) {
    isScroller = true;
    scrollers.push_back({sv.tag, {o, sv.layoutMetrics.frame.size}, it->second});
    childOrigin.x -= it->second.x;
    childOrigin.y -= it->second.y;
  }
  for (Tag c : node.children)
    if (const HostView* ch = tree.find(c)) collect(tree, *ch, childOrigin, scrollers, offsets, modal);
  if (isScroller) scrollers.pop_back();
}

const FocusEngine::Candidate* FocusEngine::find(Tag tag) const {
  for (const auto& c : candidates_)
    if (c.view.tag == tag) return &c;
  return nullptr;
}

Rect FocusEngine::focusedFrame() const {
  const Candidate* c = find(focused_);
  return c ? c->frame : Rect{};
}

void FocusEngine::update(const std::map<SurfaceId, std::unique_ptr<ViewTree>>& trees,
                         const ScrollOffsets& offsets) {
  candidates_.clear();
  modalCount_ = 0;
  topLayer_ = 0;
  std::vector<ScrollAncestor> scrollers;
  bool first = true;
  for (const auto& [sid, tree] : trees) {
    const HostView* root = tree->find(tree->rootTag());
    if (!root) continue;
    int layer = 0;
    if (!first && !root->children.empty()) topLayer_ = layer = ++modalCount_; // a surface over the app (LogBox)
    first = false;
    collect(*tree, *root, {0, 0}, scrollers, offsets, layer);
  }
  // While a <Modal> (or a surface over the app) is shown only its views (the topmost one's) can
  // take focus; when it closes, focus goes back to where it was.
  int top = topLayer_;
  candidates_.erase(std::remove_if(candidates_.begin(), candidates_.end(), [top](const Candidate& c) { return c.modal != top; }),
                    candidates_.end());
  bool inModal = top > 0;
  if (inModal && !inModal_) focusBeforeModal_ = focused_;
  if (!inModal && inModal_) {
    inModal_ = false;
    Tag back = focusBeforeModal_;
    focusBeforeModal_ = -1;
    if (back >= 0 && find(back)) {
      setFocus(back);
      return;
    }
  }
  inModal_ = inModal;

  static size_t lastCount = size_t(-1);
  if (candidates_.size() != lastCount) {
    lastCount = candidates_.size();
    std::printf("[focus] %zu focusable views\n", lastCount);
  }
  // a newly preferred view takes focus (like Android TV's hasTVPreferredFocus)
  for (const auto& c : candidates_) {
    if (c.preferred && c.view.tag != lastPreferred_) {
      lastPreferred_ = c.view.tag;
      setFocus(c.view.tag);
      return;
    }
  }
  if (focused_ >= 0 && find(focused_)) return;
  focused_ = -1;
  const Candidate* best = nullptr;
  for (const auto& c : candidates_) {
    if (!best || c.frame.origin.y < best->frame.origin.y - 1 ||
        (std::abs(c.frame.origin.y - best->frame.origin.y) <= 1 && c.frame.origin.x < best->frame.origin.x))
      best = &c;
  }
  if (best) setFocus(best->view.tag);
}

void FocusEngine::setFocus(Tag tag) {
  if (tag == focused_) return;
  if (const Candidate* old = find(focused_))
    std::static_pointer_cast<const BaseViewEventEmitter>(old->view.eventEmitter)->onBlur();
  focused_ = tag;
  if (const Candidate* now = find(tag)) {
    std::static_pointer_cast<const BaseViewEventEmitter>(now->view.eventEmitter)->onFocus();
    if (reveal_ && !now->scrollers.empty()) reveal_(now->scrollers, now->frame);
  }
}

bool FocusEngine::move(FocusDirection dir) {
  const Candidate* cur = find(focused_);
  if (!cur) return false;
  const Rect a = cur->frame;
  const float acx = a.origin.x + a.size.width / 2, acy = a.origin.y + a.size.height / 2;
  const Candidate* best = nullptr;
  float bestScore = std::numeric_limits<float>::max();
  for (const auto& c : candidates_) {
    if (c.view.tag == focused_) continue;
    const Rect b = c.frame;
    float major, minor; // distance along / across the direction
    switch (dir) {
      case FocusDirection::Left:
        if (b.origin.x + b.size.width > a.origin.x + 1 && b.origin.x >= a.origin.x) continue;
        major = a.origin.x - (b.origin.x + b.size.width);
        minor = std::abs((b.origin.y + b.size.height / 2) - acy);
        break;
      case FocusDirection::Right:
        if (b.origin.x < a.origin.x + a.size.width - 1 && b.origin.x + b.size.width <= a.origin.x + a.size.width) continue;
        major = b.origin.x - (a.origin.x + a.size.width);
        minor = std::abs((b.origin.y + b.size.height / 2) - acy);
        break;
      case FocusDirection::Up:
        if (b.origin.y + b.size.height > a.origin.y + 1 && b.origin.y >= a.origin.y) continue;
        major = a.origin.y - (b.origin.y + b.size.height);
        minor = std::abs((b.origin.x + b.size.width / 2) - acx);
        break;
      case FocusDirection::Down:
        if (b.origin.y < a.origin.y + a.size.height - 1 && b.origin.y + b.size.height <= a.origin.y + a.size.height) continue;
        major = b.origin.y - (a.origin.y + a.size.height);
        minor = std::abs((b.origin.x + b.size.width / 2) - acx);
        break;
    }
    major = std::max(major, 0.0f);
    // beams that overlap the current view in the cross axis are strongly preferred
    bool overlaps = (dir == FocusDirection::Left || dir == FocusDirection::Right)
        ? (b.origin.y < a.origin.y + a.size.height && b.origin.y + b.size.height > a.origin.y)
        : (b.origin.x < a.origin.x + a.size.width && b.origin.x + b.size.width > a.origin.x);
    float score = (overlaps ? 0 : 1e6f) + 13 * major * major + minor * minor;
    if (score < bestScore) { bestScore = score; best = &c; }
  }
  if (!best) return false;
  setFocus(best->view.tag);
  return true;
}

bool FocusEngine::focusAt(Point p) {
  const Candidate* hit = nullptr;
  for (const auto& c : candidates_) {
    const Rect& r = c.frame;
    bool inside = p.x >= r.origin.x && p.y >= r.origin.y && p.x < r.origin.x + r.size.width && p.y < r.origin.y + r.size.height;
    // inside every ancestor scroll viewport too (content scrolled out of view can't be pointed at)
    for (const auto& s : c.scrollers) {
      const Rect& v = s.viewport;
      inside = inside && p.x >= v.origin.x && p.y >= v.origin.y && p.x < v.origin.x + v.size.width && p.y < v.origin.y + v.size.height;
    }
    if (inside && (!hit || r.size.width * r.size.height <= hit->frame.size.width * hit->frame.size.height)) hit = &c;
  }
  if (!hit) return false;
  if (hit->view.tag != focused_) {
    auto saved = reveal_;
    reveal_ = nullptr; // pointing at something must not scroll it away from the pointer
    setFocus(hit->view.tag);
    reveal_ = saved;
  }
  return true;
}

bool FocusEngine::activate() {
  const Candidate* cur = find(focused_);
  if (!cur) return false;
  // A keyboard-style click: no pointerType, so Pressability treats it as a press (onPress).
  cur->view.eventEmitter->dispatchEvent("click", folly::dynamic::object(), RawEvent::Category::Discrete);
  return true;
}

} // namespace rnwebos
