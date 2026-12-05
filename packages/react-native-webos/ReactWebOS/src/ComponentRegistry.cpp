#include "ComponentRegistry.h"
#include "components/textinput/WebOSTextInput.h"
#include "components/video/WebOSVideoSurface.h"
#include "components/lottie/LottieAnimationView.h"
#include "components/svg/WebOSSvg.h"
#include <react/renderer/components/image/ImageComponentDescriptor.h>
#include <react/renderer/components/modal/ModalHostViewComponentDescriptor.h>
#include <react/renderer/components/scrollview/ScrollViewComponentDescriptor.h>
#include <react/renderer/components/text/ParagraphComponentDescriptor.h>
#include <react/renderer/components/text/RawTextComponentDescriptor.h>
#include <react/renderer/components/text/TextComponentDescriptor.h>
#include <react/renderer/components/view/ViewComponentDescriptor.h>

using namespace facebook::react;

namespace rnwebos {
ComponentRegistryFactory defaultComponentRegistryFactory() {
  return [](const EventDispatcher::Weak& eventDispatcher,
            const std::shared_ptr<const ContextContainer>& contextContainer) {
    static auto providers = [] {
      auto r = std::make_shared<ComponentDescriptorProviderRegistry>();
      r->add(concreteComponentDescriptorProvider<ViewComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<ParagraphComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<TextComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<RawTextComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<ImageComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<ScrollViewComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<ModalHostViewComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<WebOSTextInputComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<WebOSVideoSurfaceComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<LottieAnimationViewComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<WebOSSvgViewComponentDescriptor>());
      r->add(concreteComponentDescriptorProvider<WebOSSvgNodeComponentDescriptor>());
      return r;
    }();
    return providers->createComponentDescriptorRegistry({eventDispatcher, contextContainer, nullptr});
  };
}
} // namespace rnwebos
