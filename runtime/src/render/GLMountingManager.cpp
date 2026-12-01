#include "GLMountingManager.h"
#include "../ComponentRegistry.h"

#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/graphics/Color.h>
#include <cstdio>

using namespace facebook::react;

namespace rnwebos {

static RGBA toRGBA(const SharedColor& c) {
  if (!c) return {};
  auto cc = colorComponentsFromColor(c);
  return {cc.red, cc.green, cc.blue, cc.alpha};
}

void GLMountingManager::executeMount(SurfaceId surfaceId, MountingTransaction&& transaction) {
  std::lock_guard lock(mutex_);
  pending_.push_back({surfaceId, transaction.getMutations()});
}

void GLMountingManager::dispatchCommand(const ShadowView& view, const std::string& name,
                                        const folly::dynamic&) {
  std::printf("[command] tag=%d %s (not implemented)\n", view.tag, name.c_str());
}

ComponentRegistryFactory GLMountingManager::getComponentRegistryFactory() {
  return defaultComponentRegistryFactory();
}

bool GLMountingManager::initGL() { return painter_.init(); }

bool GLMountingManager::drainPending() {
  std::vector<Pending> batch;
  {
    std::lock_guard lock(mutex_);
    batch.swap(pending_);
  }
  for (auto& p : batch) {
    auto& tree = trees_[p.surfaceId];
    if (!tree) tree = std::make_unique<ViewTree>(p.surfaceId); // root view tag == surface id
    tree->apply(p.mutations);
    if (onMounted_) onMounted_(p.surfaceId);
  }
  return !batch.empty();
}

void GLMountingManager::render(int fbWidth, int fbHeight, float scale) {
  painter_.beginFrame(fbWidth, fbHeight, {0, 0, 0, 1});
  for (auto& [sid, tree] : trees_) {
    if (const HostView* root = tree->find(tree->rootTag())) {
      paint(*tree, *root, mat4Identity(), 1.0f, scale);
    }
  }
  painter_.setScissor(0, 0, -1, -1);
}

void GLMountingManager::paint(const ViewTree& tree, const HostView& node, const Mat4& parent,
                              float opacity, float scale) {
  const auto& sv = node.view;
  const auto& frame = sv.layoutMetrics.frame;
  Mat4 model = mat4Mul(parent, mat4Translate(frame.origin.x * scale, frame.origin.y * scale));

  bool clips = false;
  if (sv.props) {
    const auto& props = static_cast<const ViewProps&>(*sv.props);
    opacity *= props.opacity;
    if (opacity <= 0.001f) return;
    if (props.transform != Transform::Identity()) {
      Transform t = props.resolveTransform(sv.layoutMetrics);
      Mat4 m;
      for (int i = 0; i < 16; ++i) m[i] = static_cast<float>(t.matrix[i]);
      m[12] *= scale;
      m[13] *= scale;
      model = mat4Mul(model, m);
    }
    BorderMetrics bm = props.resolveBorderMetrics(sv.layoutMetrics);
    BoxStyle box;
    box.width = frame.size.width * scale;
    box.height = frame.size.height * scale;
    box.fill = toRGBA(props.backgroundColor);
    box.border = toRGBA(bm.borderColors.top ? bm.borderColors.top : bm.borderColors.left);
    const auto& r = bm.borderRadii;
    box.radii[0] = r.topLeft.horizontal * scale;
    box.radii[1] = r.topRight.horizontal * scale;
    box.radii[2] = r.bottomRight.horizontal * scale;
    box.radii[3] = r.bottomLeft.horizontal * scale;
    const auto& w = bm.borderWidths;
    box.borderWidths[0] = w.left * scale;
    box.borderWidths[1] = w.top * scale;
    box.borderWidths[2] = w.right * scale;
    box.borderWidths[3] = w.bottom * scale;
    box.opacity = opacity;
    painter_.drawBox(model, box);
    clips = props.getClipsContentToBounds();
  }

  if (clips) {
    // Axis-aligned clip for the common case (translation-only); rounded/rotated clips use the
    // stencil buffer later.
    painter_.setScissor(int(model[12]), int(model[13]), int(frame.size.width * scale),
                        int(frame.size.height * scale));
  }
  for (Tag child : node.children) {
    if (const HostView* c = tree.find(child)) paint(tree, *c, model, opacity, scale);
  }
  if (clips) painter_.setScissor(0, 0, -1, -1);
}

} // namespace rnwebos
