/*
 * webOS view props: the cross-platform BaseViewProps plus the TV focus props React Native's JS
 * already sends on TV platforms (`focusable` from Pressable/Touchable*, `hasTVPreferredFocus`).
 */
#pragma once

#include <react/cxxstableapi/UmbrellaGuard.h>

#include <react/renderer/components/view/BaseViewProps.h>
#include <react/renderer/core/PropsParserContext.h>

namespace facebook::react {

class HostPlatformViewProps : public BaseViewProps {
 public:
  HostPlatformViewProps() = default;
  HostPlatformViewProps(const PropsParserContext &context, const HostPlatformViewProps &sourceProps,
                        const RawProps &rawProps);

  void setProp(const PropsParserContext &context, RawPropsPropNameHash hash, const char *propName,
               const RawValue &value);

  bool focusable{false};
  bool hasTVPreferredFocus{false};
};

} // namespace facebook::react
