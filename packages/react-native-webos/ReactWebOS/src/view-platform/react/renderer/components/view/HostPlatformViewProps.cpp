#include "HostPlatformViewProps.h"

#include <react/renderer/core/propsConversions.h>

namespace facebook::react {

HostPlatformViewProps::HostPlatformViewProps(const PropsParserContext &context,
                                             const HostPlatformViewProps &sourceProps,
                                             const RawProps &rawProps)
    : BaseViewProps(context, sourceProps, rawProps),
      focusable(convertRawProp(context, rawProps, "focusable", sourceProps.focusable, false)),
      hasTVPreferredFocus(
          convertRawProp(context, rawProps, "hasTVPreferredFocus", sourceProps.hasTVPreferredFocus, false)),
      nextFocusUp(convertRawProp(context, rawProps, "nextFocusUp", sourceProps.nextFocusUp, -1)),
      nextFocusDown(convertRawProp(context, rawProps, "nextFocusDown", sourceProps.nextFocusDown, -1)),
      nextFocusLeft(convertRawProp(context, rawProps, "nextFocusLeft", sourceProps.nextFocusLeft, -1)),
      nextFocusRight(convertRawProp(context, rawProps, "nextFocusRight", sourceProps.nextFocusRight, -1)),
      tvFocusGuide(convertRawProp(context, rawProps, "tvFocusGuide", sourceProps.tvFocusGuide, false)),
      tvFocusDisabled(convertRawProp(context, rawProps, "tvFocusDisabled", sourceProps.tvFocusDisabled, false)),
      tvFocusDestinations(
          convertRawProp(context, rawProps, "tvFocusDestinations", sourceProps.tvFocusDestinations, {})),
      tvAutoFocus(convertRawProp(context, rawProps, "tvAutoFocus", sourceProps.tvAutoFocus, false)),
      trapFocusUp(convertRawProp(context, rawProps, "trapFocusUp", sourceProps.trapFocusUp, false)),
      trapFocusDown(convertRawProp(context, rawProps, "trapFocusDown", sourceProps.trapFocusDown, false)),
      trapFocusLeft(convertRawProp(context, rawProps, "trapFocusLeft", sourceProps.trapFocusLeft, false)),
      trapFocusRight(convertRawProp(context, rawProps, "trapFocusRight", sourceProps.trapFocusRight, false)) {}

void HostPlatformViewProps::setProp(const PropsParserContext &context, RawPropsPropNameHash hash,
                                    const char *propName, const RawValue &value) {
  BaseViewProps::setProp(context, hash, propName, value);
  static auto defaults = HostPlatformViewProps{};
  switch (hash) {
    RAW_SET_PROP_SWITCH_CASE_BASIC(focusable);
    RAW_SET_PROP_SWITCH_CASE_BASIC(hasTVPreferredFocus);
    RAW_SET_PROP_SWITCH_CASE_BASIC(nextFocusUp);
    RAW_SET_PROP_SWITCH_CASE_BASIC(nextFocusDown);
    RAW_SET_PROP_SWITCH_CASE_BASIC(nextFocusLeft);
    RAW_SET_PROP_SWITCH_CASE_BASIC(nextFocusRight);
    RAW_SET_PROP_SWITCH_CASE_BASIC(tvFocusGuide);
    RAW_SET_PROP_SWITCH_CASE_BASIC(tvFocusDisabled);
    RAW_SET_PROP_SWITCH_CASE_BASIC(tvFocusDestinations);
    RAW_SET_PROP_SWITCH_CASE_BASIC(tvAutoFocus);
    RAW_SET_PROP_SWITCH_CASE_BASIC(trapFocusUp);
    RAW_SET_PROP_SWITCH_CASE_BASIC(trapFocusDown);
    RAW_SET_PROP_SWITCH_CASE_BASIC(trapFocusLeft);
    RAW_SET_PROP_SWITCH_CASE_BASIC(trapFocusRight);
  }
}

} // namespace facebook::react
