// <View> on webOS: React Native's own (the same view flattening rules as ViewShadowNode), with
// Android's `elevation` kept: React Native's C++ props drop it outside Android, and the painter
// draws it as the shadow Android would, from where the view is on screen.
#pragma once
#include <react/renderer/components/view/ConcreteViewShadowNode.h>
#include <react/renderer/components/view/ViewEventEmitter.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/components/view/ViewShadowNode.h> // ViewComponentName
#include <react/renderer/core/ConcreteComponentDescriptor.h>

namespace facebook::react {

class WebOSViewProps final : public ViewProps {
 public:
  WebOSViewProps() = default;
  WebOSViewProps(const PropsParserContext& context, const WebOSViewProps& source, const RawProps& raw);
  void setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name, const RawValue& value);
  Float elevation{0};
};

class WebOSViewShadowNode final : public ConcreteViewShadowNode<ViewComponentName, WebOSViewProps, ViewEventEmitter> {
 public:
  WebOSViewShadowNode(const ShadowNodeFragment& fragment, const ShadowNodeFamily::Shared& family, ShadowNodeTraits traits);
  WebOSViewShadowNode(const ShadowNode& sourceShadowNode, const ShadowNodeFragment& fragment);

 private:
  void initialize() noexcept;
};

using WebOSViewComponentDescriptor = ConcreteComponentDescriptor<WebOSViewShadowNode>;

} // namespace facebook::react
