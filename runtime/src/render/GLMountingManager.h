// Mounting manager that renders with GLES2. Fabric calls executeMount() on the JS thread; we queue
// the transaction and apply it on the UI (main/GL) thread in drainAndRender(), like Android/iOS do.
#pragma once
#include "FocusEngine.h"
#include "GLPainter.h"
#include "ViewTree.h"
#include <react/renderer/uimanager/IMountingManager.h>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

namespace rnwebos {

class GLMountingManager : public facebook::react::IMountingManager {
 public:
  using OnMounted = std::function<void(facebook::react::SurfaceId)>;
  explicit GLMountingManager(OnMounted onMounted) : onMounted_(std::move(onMounted)) {}

  // IMountingManager (any thread)
  void executeMount(facebook::react::SurfaceId surfaceId,
                    facebook::react::MountingTransaction&& transaction) override;
  void dispatchCommand(const facebook::react::ShadowView& view, const std::string& name,
                       const folly::dynamic& args) override;
  facebook::react::ComponentRegistryFactory getComponentRegistryFactory() override;

  // UI thread
  bool initGL();
  // Applies pending transactions; returns true if anything changed (needs a repaint).
  bool drainPending();
  void render(int fbWidth, int fbHeight, float scale);
  FocusEngine& focus() { return focus_; }

 private:
  struct Pending {
    facebook::react::SurfaceId surfaceId;
    facebook::react::ShadowViewMutationList mutations;
  };
  void paintParagraph(const facebook::react::ShadowView& sv, const Mat4& model, float opacity, float scale);
  void paint(const ViewTree& tree, const HostView& node, const Mat4& parent, float opacity, float scale);

  OnMounted onMounted_;
  std::mutex mutex_;
  std::vector<Pending> pending_;
  std::map<facebook::react::SurfaceId, std::unique_ptr<ViewTree>> trees_; // UI thread only
  GLPainter painter_;
  FocusEngine focus_;
};

} // namespace rnwebos
