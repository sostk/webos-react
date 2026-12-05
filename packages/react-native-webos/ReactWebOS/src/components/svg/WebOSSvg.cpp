#include "WebOSSvg.h"
#include <react/renderer/core/propsConversions.h>
namespace facebook::react {
const char WebOSSvgViewComponentName[] = "WebOSSvgView";
const char WebOSSvgNodeComponentName[] = "WebOSSvgNode";

WebOSSvgViewProps::WebOSSvgViewProps(const PropsParserContext& c, const WebOSSvgViewProps& s, const RawProps& r)
    : ViewProps(c, s, r),
      svgAttrs(convertRawProp(c, r, "svgAttrs", s.svgAttrs, std::string())),
      xml(convertRawProp(c, r, "xml", s.xml, std::string())) {}

void WebOSSvgViewProps::setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name,
                                const RawValue& value) {
  ViewProps::setProp(context, hash, name, value);
  static auto defaults = WebOSSvgViewProps{};
  switch (hash) {
    RAW_SET_PROP_SWITCH_CASE_BASIC(svgAttrs);
    RAW_SET_PROP_SWITCH_CASE_BASIC(xml);
  }
}

WebOSSvgNodeProps::WebOSSvgNodeProps(const PropsParserContext& c, const WebOSSvgNodeProps& s, const RawProps& r)
    : ViewProps(c, s, r),
      svgTag(convertRawProp(c, r, "svgTag", s.svgTag, std::string())),
      svgAttrs(convertRawProp(c, r, "svgAttrs", s.svgAttrs, std::string())),
      svgText(convertRawProp(c, r, "svgText", s.svgText, std::string())) {}

void WebOSSvgNodeProps::setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name,
                                const RawValue& value) {
  ViewProps::setProp(context, hash, name, value);
  static auto defaults = WebOSSvgNodeProps{};
  switch (hash) {
    RAW_SET_PROP_SWITCH_CASE_BASIC(svgTag);
    RAW_SET_PROP_SWITCH_CASE_BASIC(svgAttrs);
    RAW_SET_PROP_SWITCH_CASE_BASIC(svgText);
  }
}
} // namespace facebook::react
