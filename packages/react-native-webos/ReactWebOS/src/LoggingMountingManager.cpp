#include "LoggingMountingManager.h"
#include "ComponentRegistry.h"
#include <react/renderer/mounting/ShadowViewMutation.h>
#include <cstdio>

using namespace facebook::react;

namespace rnwebos {

static const char* typeName(ShadowViewMutation::Type t) {
  switch (t) {
    case ShadowViewMutation::Create: return "create";
    case ShadowViewMutation::Delete: return "delete";
    case ShadowViewMutation::Insert: return "insert";
    case ShadowViewMutation::Remove: return "remove";
    case ShadowViewMutation::Update: return "update";
    default: return "other";
  }
}

void LoggingMountingManager::executeMount(SurfaceId surfaceId, MountingTransaction&& transaction) {
  {
    std::lock_guard lock(mutex_);
    for (const auto& m : transaction.getMutations()) {
      const ShadowView& v = (m.type == ShadowViewMutation::Delete || m.type == ShadowViewMutation::Remove)
          ? m.oldChildShadowView : m.newChildShadowView;
      if (m.type == ShadowViewMutation::Delete) views_.erase(v.tag);
      else views_[v.tag] = v;
      const auto& f = v.layoutMetrics.frame;
      std::printf("[mount s%d] %-6s %-16s tag=%-4d parent=%-4d idx=%-2d frame=(%.0f,%.0f %.0fx%.0f)\n",
                  surfaceId, typeName(m.type), v.componentName ? v.componentName : "?", v.tag,
                  m.parentTag, m.index, f.origin.x, f.origin.y, f.size.width, f.size.height);
    }
    std::fflush(stdout);
  }
  if (onAfterMount_) onAfterMount_(surfaceId);
}

void LoggingMountingManager::dispatchCommand(const ShadowView& view, const std::string& name,
                                             const folly::dynamic&) {
  std::printf("[command] tag=%d %s\n", view.tag, name.c_str());
}

ComponentRegistryFactory LoggingMountingManager::getComponentRegistryFactory() {
  return defaultComponentRegistryFactory();
}

size_t LoggingMountingManager::viewCount() const {
  std::lock_guard lock(mutex_);
  return views_.size();
}

} // namespace rnwebos
