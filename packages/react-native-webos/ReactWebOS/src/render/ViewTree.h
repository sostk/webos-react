// Retained host view tree for one surface, built from Fabric mutations on the UI (main) thread.
#pragma once
#include <react/renderer/mounting/ShadowView.h>
#include <react/renderer/mounting/ShadowViewMutation.h>
#include <memory>
#include <unordered_map>
#include <vector>

namespace rnwebos {

struct HostView {
  facebook::react::ShadowView view;
  std::vector<facebook::react::Tag> children;
  facebook::react::Tag parent{-1};
};

class ViewTree {
 public:
  explicit ViewTree(facebook::react::Tag rootTag);
  void apply(const facebook::react::ShadowViewMutationList& mutations);
  const HostView* find(facebook::react::Tag tag) const;
  facebook::react::Tag rootTag() const { return rootTag_; }
  size_t size() const { return views_.size(); }
  const std::unordered_map<facebook::react::Tag, HostView>& views() const { return views_; }
  // a copy of the view and its descendants, as a tree rooted at it (its parent link kept)
  std::unique_ptr<ViewTree> copySubtree(facebook::react::Tag tag) const;

 private:
  facebook::react::Tag rootTag_;
  std::unordered_map<facebook::react::Tag, HostView> views_;
};

} // namespace rnwebos
