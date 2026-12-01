#pragma once
#include <react/renderer/componentregistry/ComponentDescriptorProviderRegistry.h>
#include <react/renderer/componentregistry/ComponentDescriptorRegistry.h>
#include <react/renderer/uimanager/IMountingManager.h>

namespace rnwebos {
// Core host components available on webOS. Third-party native components get registered here too.
facebook::react::ComponentRegistryFactory defaultComponentRegistryFactory();
}
