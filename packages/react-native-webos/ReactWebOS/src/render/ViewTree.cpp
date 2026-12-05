#include "ViewTree.h"
#include <algorithm>
#include <cstdio>

using namespace facebook::react;

namespace rnwebos {

ViewTree::ViewTree(Tag rootTag) : rootTag_(rootTag) {
  views_[rootTag].view.tag = rootTag;
}

void ViewTree::apply(const ShadowViewMutationList& mutations) {
  for (const auto& m : mutations) {
    switch (m.type) {
      case ShadowViewMutation::Create:
        views_[m.newChildShadowView.tag].view = m.newChildShadowView;
        break;
      case ShadowViewMutation::Delete:
        views_.erase(m.oldChildShadowView.tag);
        break;
      case ShadowViewMutation::Insert: {
        auto& parent = views_[m.parentTag];
        auto& child = views_[m.newChildShadowView.tag];
        child.view = m.newChildShadowView;
        child.parent = m.parentTag;
        size_t idx = std::min<size_t>(m.index, parent.children.size());
        parent.children.insert(parent.children.begin() + idx, m.newChildShadowView.tag);
        break;
      }
      case ShadowViewMutation::Remove: {
        auto it = views_.find(m.parentTag);
        if (it != views_.end()) {
          auto& c = it->second.children;
          c.erase(std::remove(c.begin(), c.end(), m.oldChildShadowView.tag), c.end());
        }
        if (auto ch = views_.find(m.oldChildShadowView.tag); ch != views_.end()) ch->second.parent = -1;
        break;
      }
      case ShadowViewMutation::Update:
        views_[m.newChildShadowView.tag].view = m.newChildShadowView;
        break;
      default:
        break;
    }
  }
}

std::unique_ptr<ViewTree> ViewTree::copySubtree(Tag tag) const {
  auto copy = std::make_unique<ViewTree>(tag);
  std::vector<Tag> stack{tag};
  while (!stack.empty()) {
    Tag t = stack.back();
    stack.pop_back();
    auto it = views_.find(t);
    if (it == views_.end()) continue;
    copy->views_[t] = it->second;
    for (Tag c : it->second.children) stack.push_back(c);
  }
  return copy;
}

const HostView* ViewTree::find(Tag tag) const {
  auto it = views_.find(tag);
  return it == views_.end() ? nullptr : &it->second;
}

} // namespace rnwebos
