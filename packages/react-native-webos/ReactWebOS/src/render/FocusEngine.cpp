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

void FocusEngine::collect(const ViewTree& tree, const HostView& node, Point origin, Walk& walk,
                          const ScrollOffsets& offsets, int modal) {
  const auto& sv = node.view;
  if (sv.componentName && std::strcmp(sv.componentName, "ModalHostView") == 0) {
    // a <Modal>'s content is on screen from the origin, above everything (as it is painted)
    int id = ++modalCount_;
    topLayer_ = id;
    Walk inner;
    for (Tag c : node.children)
      if (const HostView* ch = tree.find(c)) collect(tree, *ch, {0, 0}, inner, offsets, id);
    return;
  }
  Point o{origin.x + sv.layoutMetrics.frame.origin.x, origin.y + sv.layoutMetrics.frame.origin.y};
  bool isGuide = false;
  if (sv.props) {
    const auto& p = static_cast<const ViewProps&>(*sv.props);
    if (p.opacity <= 0) return;
    if (p.tvFocusGuide && p.tvFocusDisabled) return; // focusable={false}: nothing inside takes focus
    if ((p.focusable || p.hasTVPreferredFocus) && sv.eventEmitter) {
      Rect frame{o, sv.layoutMetrics.frame.size};
      bool take = true;
      if (walk.svg >= 0) { // an element of an <svg>: where it is drawn (none until it is)
        auto b = svgBounds_ ? svgBounds_(walk.svg, sv.tag) : std::nullopt;
        take = b.has_value();
        if (take) {
          const Rect& f = walk.svgFrame;
          frame = {{f.origin.x + b->origin.x * f.size.width, f.origin.y + b->origin.y * f.size.height},
                   {b->size.width * f.size.width, b->size.height * f.size.height}};
        }
      }
      if (take)
        candidates_.push_back({sv, frame, p.hasTVPreferredFocus, walk.scrollers, modal, walk.ancestors, walk.guides,
                               walk.svg, walk.svgFrame});
    }
    if (p.tvFocusGuide) {
      isGuide = true;
      guides_.push_back({sv.tag, {o, sv.layoutMetrics.frame.size}, p.tvFocusDestinations, p.tvAutoFocus,
                         {p.trapFocusUp, p.trapFocusDown, p.trapFocusLeft, p.trapFocusRight}, modal, walk.guides});
      walk.guides.push_back(int(guides_.size()) - 1);
    }
  }
  Point childOrigin = o;
  bool isScroller = false;
  if (auto it = offsets.find(sv.tag); it != offsets.end()) {
    isScroller = true;
    walk.scrollers.push_back({sv.tag, {o, sv.layoutMetrics.frame.size}, it->second});
    childOrigin.x -= it->second.x;
    childOrigin.y -= it->second.y;
  }
  walk.ancestors.push_back(sv.tag);
  const Tag outerSvg = walk.svg;
  const Rect outerSvgFrame = walk.svgFrame;
  if (sv.componentName && std::strcmp(sv.componentName, "WebOSSvgView") == 0) {
    walk.svg = sv.tag;
    walk.svgFrame = {o, sv.layoutMetrics.frame.size};
  }
  for (Tag c : node.children)
    if (const HostView* ch = tree.find(c)) collect(tree, *ch, childOrigin, walk, offsets, modal);
  walk.svg = outerSvg;
  walk.svgFrame = outerSvgFrame;
  walk.ancestors.pop_back();
  if (isScroller) walk.scrollers.pop_back();
  if (isGuide) walk.guides.pop_back();
}

bool FocusEngine::inside(const Candidate& c, int guide) const {
  return std::find(c.guides.begin(), c.guides.end(), guide) != c.guides.end();
}

// The top-left focusable view in `tag`'s subtree (the preferred one first).
const FocusEngine::Candidate* FocusEngine::firstIn(Tag tag) const {
  const Candidate* best = nullptr;
  for (const auto& c : candidates_) {
    if (std::find(c.ancestors.begin(), c.ancestors.end(), tag) == c.ancestors.end()) continue;
    if (c.preferred) return &c;
    if (!best || c.frame.origin.y < best->frame.origin.y - 1 ||
        (std::abs(c.frame.origin.y - best->frame.origin.y) <= 1 && c.frame.origin.x < best->frame.origin.x))
      best = &c;
  }
  return best;
}

const FocusEngine::Candidate* FocusEngine::resolve(Tag tag, int depth) const {
  if (tag < 0 || depth > 4) return nullptr;
  for (size_t i = 0; i < guides_.size(); ++i) // a guide: where entering it leads
    if (guides_[i].tag == tag) {
      if (const Candidate* c = enter(guides_[i], depth + 1)) return c;
      break;
    }
  if (const Candidate* c = find(tag)) return c;
  return firstIn(tag);
}

const FocusEngine::Candidate* FocusEngine::enter(const Guide& g, int depth) const {
  for (int d : g.destinations)
    if (const Candidate* c = resolve(d, depth)) return c;
  if (g.autoFocus) {
    if (auto it = guideLast_.find(g.tag); it != guideLast_.end())
      if (const Candidate* c = find(it->second)) return c;
    return firstIn(g.tag);
  }
  return nullptr;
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
  guides_.clear();
  modalCount_ = 0;
  topLayer_ = 0;
  bool first = true;
  for (const auto& [sid, tree] : trees) {
    const HostView* root = tree->find(tree->rootTag());
    if (!root) continue;
    int layer = 0;
    if (!first && !root->children.empty()) topLayer_ = layer = ++modalCount_; // a surface over the app (LogBox)
    first = false;
    Walk walk;
    collect(*tree, *root, {0, 0}, walk, offsets, layer);
  }
  // While a <Modal> (or a surface over the app) is shown only its views (the topmost one's) can
  // take focus; when it closes, focus goes back to where it was.
  int top = topLayer_;
  candidates_.erase(std::remove_if(candidates_.begin(), candidates_.end(), [top](const Candidate& c) { return c.modal != top; }),
                    candidates_.end());
  for (auto it = guideLast_.begin(); it != guideLast_.end();) // forget guides that are gone
    it = std::any_of(guides_.begin(), guides_.end(), [&](const Guide& g) { return g.tag == it->first; }) ? std::next(it)
                                                                                                         : guideLast_.erase(it);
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
  // Forget preferred views that were unmounted or stopped being preferred: they count as new if
  // they come back. Hidden ones (opacity 0, a screen under another) stay: shown again they
  // don't take focus a second time (a screen returned to keeps the focus it had).
  for (auto it = preferredSeen_.begin(); it != preferredSeen_.end();) {
    bool still = false;
    for (const auto& [sid, tree] : trees)
      if (const HostView* v = tree->find(*it); v && v->view.props &&
          static_cast<const ViewProps&>(*v->view.props).hasTVPreferredFocus) { still = true; break; }
    it = still ? std::next(it) : preferredSeen_.erase(it);
  }
  // a newly preferred view takes focus (like Android TV's hasTVPreferredFocus)
  for (const auto& c : candidates_) {
    if (c.preferred && preferredSeen_.insert(c.view.tag).second) {
      setFocus(c.view.tag);
      return;
    }
  }
  if (const Candidate* c = focused_ >= 0 ? find(focused_) : nullptr) {
    if (revealLater_ == focused_ && reveal_) reveal(*c); // laid out now?
    return;
  }
  // the focused view went: back to the latest one focused before that is still there
  for (auto it = history_.rbegin(); it != history_.rend(); ++it)
    if (*it != focused_ && find(*it)) {
      std::printf("[focus] focused view gone: back to %d\n", *it);
      setFocus(*it);
      return;
    }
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
  if (focusedEmitter_) std::static_pointer_cast<const BaseViewEventEmitter>(focusedEmitter_)->onBlur();
  focusedEmitter_ = nullptr;
  focused_ = tag;
  if (tag >= 0) {
    history_.erase(std::remove(history_.begin(), history_.end(), tag), history_.end());
    history_.push_back(tag);
    if (history_.size() > 64) history_.erase(history_.begin());
  }
  if (const Candidate* now = find(tag)) {
    focusedEmitter_ = now->view.eventEmitter;
    for (int g : now->guides) guideLast_[guides_[size_t(g)].tag] = tag;
    std::static_pointer_cast<const BaseViewEventEmitter>(now->view.eventEmitter)->onFocus();
    revealLater_ = -1;
    if (reveal_ && !now->scrollers.empty()) reveal(*now);
  }
}

// Scrolls the focused view into sight. A scroller not laid out yet (a list focused in the frame it
// first appears) has no viewport: revealing in it then scrolled by the item's own size and hid
// the item, so it waits for the next update.
void FocusEngine::reveal(const Candidate& c) {
  for (const auto& s : c.scrollers)
    if (s.viewport.size.width <= 0 || s.viewport.size.height <= 0) {
      revealLater_ = c.view.tag;
      return;
    }
  revealLater_ = -1;
  reveal_(c.scrollers, c.frame);
}

bool FocusEngine::move(FocusDirection dir) {
  const Candidate* cur = find(focused_);
  if (!cur) return false;
  // 1. the focused view's nextFocus<Dir>
  if (cur->view.props) {
    const auto& p = static_cast<const ViewProps&>(*cur->view.props);
    int next = dir == FocusDirection::Up ? p.nextFocusUp : dir == FocusDirection::Down ? p.nextFocusDown
             : dir == FocusDirection::Left ? p.nextFocusLeft : p.nextFocusRight;
    if (const Candidate* c = resolve(next); c && c->view.tag != focused_) {
      setFocus(c->view.tag);
      return true;
    }
  }
  // 2. a guide around the focused view that traps this direction: only its views are reachable
  int trap = -1;
  for (auto it = cur->guides.rbegin(); it != cur->guides.rend(); ++it)
    if (guides_[size_t(*it)].trap[int(dir)]) { trap = *it; break; }

  // 3. the best view (or empty guide with destinations) that way
  const Rect a = cur->frame;
  const float acx = a.origin.x + a.size.width / 2, acy = a.origin.y + a.size.height / 2;
  auto score = [&](const Rect& b, float& out) {
    float major, minor; // distance along / across the direction
    switch (dir) {
      case FocusDirection::Left:
        if (b.origin.x + b.size.width > a.origin.x + 1 && b.origin.x >= a.origin.x) return false;
        major = a.origin.x - (b.origin.x + b.size.width);
        minor = std::abs((b.origin.y + b.size.height / 2) - acy);
        break;
      case FocusDirection::Right:
        if (b.origin.x < a.origin.x + a.size.width - 1 && b.origin.x + b.size.width <= a.origin.x + a.size.width) return false;
        major = b.origin.x - (a.origin.x + a.size.width);
        minor = std::abs((b.origin.y + b.size.height / 2) - acy);
        break;
      case FocusDirection::Up:
        if (b.origin.y + b.size.height > a.origin.y + 1 && b.origin.y >= a.origin.y) return false;
        major = a.origin.y - (b.origin.y + b.size.height);
        minor = std::abs((b.origin.x + b.size.width / 2) - acx);
        break;
      case FocusDirection::Down:
        if (b.origin.y < a.origin.y + a.size.height - 1 && b.origin.y + b.size.height <= a.origin.y + a.size.height) return false;
        major = b.origin.y - (a.origin.y + a.size.height);
        minor = std::abs((b.origin.x + b.size.width / 2) - acx);
        break;
    }
    major = std::max(major, 0.0f);
    // beams that overlap the current view in the cross axis are strongly preferred
    bool overlaps = (dir == FocusDirection::Left || dir == FocusDirection::Right)
        ? (b.origin.y < a.origin.y + a.size.height && b.origin.y + b.size.height > a.origin.y)
        : (b.origin.x < a.origin.x + a.size.width && b.origin.x + b.size.width > a.origin.x);
    out = (overlaps ? 0 : 1e6f) + 13 * major * major + minor * minor;
    return true;
  };
  // A view in a ScrollView the focused one is not in:
  // - scrolled out of it, it is hidden: taken only if the whole ScrollView is that way (going into a
  //   list below scrolls to it; Left from a row's first card doesn't go to another row's hidden ones)
  // - Left and Right don't go to a list above or below the focused view: at the end of a row's cards
  //   (or of those mounted so far, the key held) focus stays in the row
  auto has = [](const std::vector<ScrollAncestor>& list, Tag tag) {
    return std::any_of(list.begin(), list.end(), [tag](const ScrollAncestor& s) { return s.tag == tag; });
  };
  auto overlapX = [](const Rect& r, const Rect& q) { return r.origin.x < q.origin.x + q.size.width && q.origin.x < r.origin.x + r.size.width; };
  auto overlapY = [](const Rect& r, const Rect& q) { return r.origin.y < q.origin.y + q.size.height && q.origin.y < r.origin.y + r.size.height; };
  auto wholeThatWay = [&](const Rect& v) {
    switch (dir) {
      case FocusDirection::Left: return v.origin.x + v.size.width <= a.origin.x + 1;
      case FocusDirection::Right: return v.origin.x >= a.origin.x + a.size.width - 1;
      case FocusDirection::Up: return v.origin.y + v.size.height <= a.origin.y + 1;
      case FocusDirection::Down: return v.origin.y >= a.origin.y + a.size.height - 1;
    }
    return true;
  };
  const bool sideways = dir == FocusDirection::Left || dir == FocusDirection::Right;
  auto reachable = [&](const Candidate& c) {
    for (const auto& s : c.scrollers) {
      if (has(cur->scrollers, s.tag)) continue;
      const Rect& v = s.viewport;
      if (!(overlapX(c.frame, v) && overlapY(c.frame, v)) && !wholeThatWay(v)) return false;
      if (sideways && overlapX(a, v) && !overlapY(a, v)) return false;
    }
    return true;
  };
  const Candidate* best = nullptr;
  const Guide* bestGuide = nullptr;
  float bestScore = std::numeric_limits<float>::max();
  for (const auto& c : candidates_) {
    if (c.view.tag == focused_ || (trap >= 0 && !inside(c, trap))) continue;
    float s;
    if (score(c.frame, s) && s < bestScore && reachable(c)) { bestScore = s; best = &c; bestGuide = nullptr; }
  }
  // a guide with destinations takes focus as a region of its own, even with nothing focusable inside
  for (size_t i = 0; i < guides_.size(); ++i) {
    const Guide& g = guides_[i];
    if (g.destinations.empty() || g.modal != topLayer_ || inside(*cur, int(i))) continue;
    if (trap >= 0 && std::find(g.outer.begin(), g.outer.end(), trap) == g.outer.end()) continue;
    float s;
    if (score(g.frame, s) && s < bestScore) { bestScore = s; bestGuide = &g; best = nullptr; }
  }
  const Candidate* target = best;
  if (bestGuide) {
    target = enter(*bestGuide);
  } else if (best) {
    // 4. entering a guide (the outermost one newly entered) may send focus elsewhere
    for (int gi : best->guides) {
      if (inside(*cur, gi)) continue;
      if (const Candidate* c = enter(guides_[size_t(gi)])) target = c;
      break;
    }
  }
  static const char* names[] = {"up", "down", "left", "right"};
  if (!target || target->view.tag == focused_) {
    std::printf("[focus] %s from %d (%.0f,%.0f): nothing that way\n", names[int(dir)], focused_, a.origin.x, a.origin.y);
    return trap >= 0; // trapped: the key is used up
  }
  std::printf("[focus] %s %d (%.0f,%.0f) -> %d (%.0f,%.0f)\n", names[int(dir)], focused_, a.origin.x, a.origin.y,
              target->view.tag, target->frame.origin.x, target->frame.origin.y);
  setFocus(target->view.tag);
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
    // an <svg> element: on its shape, not only its bounds
    if (inside && c.svg >= 0 && svgHit_ && c.svgFrame.size.width > 0 && c.svgFrame.size.height > 0)
      inside = svgHit_(c.svg, c.view.tag, (p.x - c.svgFrame.origin.x) / c.svgFrame.size.width,
                       (p.y - c.svgFrame.origin.y) / c.svgFrame.size.height);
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

bool FocusEngine::requestFocus(Tag tag) {
  const Candidate* hit = find(tag);
  for (size_t i = 0; !hit && i < candidates_.size(); ++i) {
    const auto& a = candidates_[i].ancestors;
    if (std::find(a.begin(), a.end(), tag) != a.end()) hit = &candidates_[i];
  }
  if (!hit) return false;
  if (hit->view.tag != focused_) setFocus(hit->view.tag);
  return true;
}

void FocusEngine::pressIn() {
  const Candidate* cur = find(focused_);
  pressed_ = cur ? focused_ : -1;
  if (cur) cur->view.eventEmitter->dispatchEvent("pressIn", folly::dynamic::object(), RawEvent::Category::ContinuousStart);
}

void FocusEngine::pressOut() {
  const Candidate* cur = find(pressed_);
  pressed_ = -1;
  if (cur) cur->view.eventEmitter->dispatchEvent("pressOut", folly::dynamic::object(), RawEvent::Category::ContinuousEnd);
}

} // namespace rnwebos
