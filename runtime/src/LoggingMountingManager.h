// M2 mounting manager: applies Fabric mutations to a flat view registry and logs them.
// Replaced by the GLES renderer in M3; kept for headless runs (--headless) and tests.
#pragma once
#include <react/renderer/uimanager/IMountingManager.h>
#include <functional>
#include <mutex>
#include <unordered_map>

namespace rnwebos {

class LoggingMountingManager : public facebook::react::IMountingManager {
 public:
  explicit LoggingMountingManager(std::function<void(facebook::react::SurfaceId)> onAfterMount)
      : onAfterMount_(std::move(onAfterMount)) {}
  void executeMount(facebook::react::SurfaceId surfaceId,
                    facebook::react::MountingTransaction&& transaction) override;
  void dispatchCommand(const facebook::react::ShadowView& view, const std::string& name,
                       const folly::dynamic& args) override;
  facebook::react::ComponentRegistryFactory getComponentRegistryFactory() override;
  size_t viewCount() const;

 private:
  std::function<void(facebook::react::SurfaceId)> onAfterMount_;
  mutable std::mutex mutex_;
  std::unordered_map<facebook::react::Tag, facebook::react::ShadowView> views_;
};

} // namespace rnwebos
