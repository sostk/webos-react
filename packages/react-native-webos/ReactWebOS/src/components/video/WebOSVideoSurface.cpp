#include "WebOSVideoSurface.h"
#include <react/renderer/core/propsConversions.h>
namespace facebook::react {
const char WebOSVideoSurfaceComponentName[] = "WebOSVideoSurface";

WebOSVideoSurfaceProps::WebOSVideoSurfaceProps(const PropsParserContext& c, const WebOSVideoSurfaceProps& s, const RawProps& r)
    : ViewProps(c, s, r),
      sourceWidth(convertRawProp(c, r, "sourceWidth", s.sourceWidth, 0)),
      sourceHeight(convertRawProp(c, r, "sourceHeight", s.sourceHeight, 0)),
      mediaSlot(convertRawProp(c, r, "mediaSlot", s.mediaSlot, -1)),
      resizeMode(convertRawProp(c, r, "resizeMode", s.resizeMode, std::string("contain"))) {}

void WebOSVideoSurfaceProps::setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name,
                                     const RawValue& value) {
  ViewProps::setProp(context, hash, name, value);
  static auto defaults = WebOSVideoSurfaceProps{};
  switch (hash) {
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceWidth);
    RAW_SET_PROP_SWITCH_CASE_BASIC(sourceHeight);
    RAW_SET_PROP_SWITCH_CASE_BASIC(mediaSlot);
    RAW_SET_PROP_SWITCH_CASE_BASIC(resizeMode);
  }
}
}
