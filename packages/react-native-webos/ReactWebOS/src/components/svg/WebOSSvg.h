// react-native-svg on webOS (compat/react-native-svg.js): WebOSSvgView is the <svg> root, a View
// whose WebOSSvgNode descendants are the document's elements (tag, attribute text, text content).
// The painter rebuilds the document from them and render/SvgRenderer draws it with ThorVG.
#pragma once
#include <string>
#include <react/renderer/components/view/ConcreteViewShadowNode.h>
#include <react/renderer/components/view/ViewEventEmitter.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/core/ConcreteComponentDescriptor.h>

namespace facebook::react {

extern const char WebOSSvgViewComponentName[];
extern const char WebOSSvgNodeComponentName[];

class WebOSSvgViewProps final : public ViewProps {
 public:
  WebOSSvgViewProps() = default;
  WebOSSvgViewProps(const PropsParserContext& context, const WebOSSvgViewProps& source, const RawProps& raw);
  void setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name, const RawValue& value);
  std::string svgAttrs; // the root's attributes (viewBox, preserveAspectRatio, inherited paint)
  std::string xml;      // a whole document instead (SvgXml, SvgUri)
};

class WebOSSvgNodeProps final : public ViewProps {
 public:
  WebOSSvgNodeProps() = default;
  WebOSSvgNodeProps(const PropsParserContext& context, const WebOSSvgNodeProps& source, const RawProps& raw);
  void setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name, const RawValue& value);
  std::string svgTag, svgAttrs, svgText; // attributes and text already escaped
};

using WebOSSvgViewShadowNode = ConcreteViewShadowNode<WebOSSvgViewComponentName, WebOSSvgViewProps, ViewEventEmitter>;
using WebOSSvgViewComponentDescriptor = ConcreteComponentDescriptor<WebOSSvgViewShadowNode>;
using WebOSSvgNodeShadowNode = ConcreteViewShadowNode<WebOSSvgNodeComponentName, WebOSSvgNodeProps, ViewEventEmitter>;
using WebOSSvgNodeComponentDescriptor = ConcreteComponentDescriptor<WebOSSvgNodeShadowNode>;

} // namespace facebook::react
