/*
 * webOS view props: the cross-platform BaseViewProps plus the TV focus props React Native's JS
 * already sends on TV platforms (`focusable` from Pressable/Touchable*, `hasTVPreferredFocus`,
 * `nextFocusUp/Down/Left/Right`), and the props of react-native-webos's TVFocusGuideView.
 */
#pragma once

#include <react/cxxstableapi/UmbrellaGuard.h>

#include <react/renderer/components/view/BaseViewProps.h>
#include <react/renderer/core/PropsParserContext.h>

#include <vector>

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
  // the view to focus on that arrow from this one (a tag, as findNodeHandle gives; -1: none)
  int nextFocusUp{-1};
  int nextFocusDown{-1};
  int nextFocusLeft{-1};
  int nextFocusRight{-1};
  // TVFocusGuideView
  bool tvFocusGuide{false};
  bool tvFocusDisabled{false};          // focusable={false}: nothing inside takes focus
  std::vector<int> tvFocusDestinations; // where focus goes when it enters the guide
  bool tvAutoFocus{false};              // entering, back to the child focused last
  bool trapFocusUp{false};
  bool trapFocusDown{false};
  bool trapFocusLeft{false};
  bool trapFocusRight{false};
};

} // namespace facebook::react
