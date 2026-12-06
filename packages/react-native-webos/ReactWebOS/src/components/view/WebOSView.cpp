// ViewShadowNode::initialize() is React Native's (MIT, ReactCommon/react/renderer/components/view/
// ViewShadowNode.cpp), with elevation and accessibilityLiveRegion (Audio Guidance follows the
// text inside it, so its children must stay its own) added: keep it in step on upgrades.
#include "WebOSView.h"
#include <react/renderer/components/view/HostPlatformViewTraitsInitializer.h>
#include <react/renderer/components/view/primitives.h>
#include <react/renderer/core/propsConversions.h>

namespace facebook::react {

WebOSViewProps::WebOSViewProps(const PropsParserContext& c, const WebOSViewProps& s, const RawProps& r)
    : ViewProps(c, s, r), elevation(convertRawProp(c, r, "elevation", s.elevation, Float(0))) {}

void WebOSViewProps::setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name,
                             const RawValue& value) {
  ViewProps::setProp(context, hash, name, value);
  static auto defaults = WebOSViewProps{};
  switch (hash) {
    RAW_SET_PROP_SWITCH_CASE_BASIC(elevation);
  }
}

WebOSViewShadowNode::WebOSViewShadowNode(const ShadowNodeFragment& fragment, const ShadowNodeFamily::Shared& family,
                                         ShadowNodeTraits traits)
    : ConcreteViewShadowNode(fragment, family, traits) {
  initialize();
}

WebOSViewShadowNode::WebOSViewShadowNode(const ShadowNode& sourceShadowNode, const ShadowNodeFragment& fragment)
    : ConcreteViewShadowNode(sourceShadowNode, fragment) {
  initialize();
}

void WebOSViewShadowNode::initialize() noexcept {
  auto& viewProps = static_cast<const WebOSViewProps&>(*props_);

  auto hasBorder = [&]() {
    for (auto edge : yoga::ordinals<yoga::Edge>()) {
      if (viewProps.yogaStyle.border(edge).isDefined()) return true;
    }
    return false;
  };

  bool formsStackingContext = !viewProps.collapsable || viewProps.pointerEvents == PointerEventsMode::BoxOnly ||
      viewProps.pointerEvents == PointerEventsMode::None || !viewProps.nativeId.empty() || viewProps.accessible ||
      viewProps.opacity != 1.0 || viewProps.transform != Transform{} ||
      (viewProps.zIndex.has_value() && viewProps.yogaStyle.positionType() != yoga::PositionType::Static) ||
      viewProps.yogaStyle.display() == yoga::Display::None || viewProps.getClipsContentToBounds() ||
      viewProps.events.bits.any() || isColorMeaningful(viewProps.shadowColor) ||
      viewProps.accessibilityElementsHidden || viewProps.accessibilityViewIsModal ||
      viewProps.importantForAccessibility != ImportantForAccessibility::Auto || viewProps.removeClippedSubviews ||
      viewProps.cursor != Cursor::Auto || !viewProps.filter.empty() || viewProps.mixBlendMode != BlendMode::Normal ||
      viewProps.isolation == Isolation::Isolate || HostPlatformViewTraitsInitializer::formsStackingContext(viewProps) ||
      !viewProps.accessibilityOrder.empty() || viewProps.elevation > 0 ||
      viewProps.accessibilityLiveRegion != AccessibilityLiveRegion::None; // its children stay its own

  bool formsView = formsStackingContext || isColorMeaningful(viewProps.backgroundColor) || hasBorder() ||
      !viewProps.testId.empty() || !viewProps.boxShadow.empty() || !viewProps.backgroundImage.empty() ||
      HostPlatformViewTraitsInitializer::formsView(viewProps) || viewProps.outlineWidth > 0;

  if (formsView) traits_.set(ShadowNodeTraits::Trait::FormsView);
  else traits_.unset(ShadowNodeTraits::Trait::FormsView);
  if (formsStackingContext) traits_.set(ShadowNodeTraits::Trait::FormsStackingContext);
  else traits_.unset(ShadowNodeTraits::Trait::FormsStackingContext);
  if (!viewProps.collapsableChildren) traits_.set(ShadowNodeTraits::Trait::ChildrenFormStackingContext);
  else traits_.unset(ShadowNodeTraits::Trait::ChildrenFormStackingContext);
}

} // namespace facebook::react
