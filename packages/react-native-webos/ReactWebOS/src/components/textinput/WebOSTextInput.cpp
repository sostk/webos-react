#include "WebOSTextInput.h"
#include "../../text/TextLayout.h"

#include <react/renderer/core/propsConversions.h>
#include <react/renderer/graphics/conversions.h>
#include <cmath>

namespace facebook::react {

const char WebOSTextInputComponentName[] = "WebOSTextInput";

WebOSTextInputProps::WebOSTextInputProps(const PropsParserContext& c, const WebOSTextInputProps& s, const RawProps& r)
    : ViewProps(c, s, r),
      BaseTextProps(c, s, r),
      text(convertRawProp(c, r, "text", s.text, {})),
      placeholder(convertRawProp(c, r, "placeholder", s.placeholder, {})),
      placeholderTextColor(convertRawProp(c, r, "placeholderTextColor", s.placeholderTextColor, {})),
      selectionColor(convertRawProp(c, r, "selectionColor", s.selectionColor, {})),
      secureTextEntry(convertRawProp(c, r, "secureTextEntry", s.secureTextEntry, false)),
      editable(convertRawProp(c, r, "editable", s.editable, true)),
      maxLength(convertRawProp(c, r, "maxLength", s.maxLength, 0)),
      mostRecentEventCount(convertRawProp(c, r, "mostRecentEventCount", s.mostRecentEventCount, 0)),
      autoFocus(convertRawProp(c, r, "autoFocus", s.autoFocus, false)) {}

void WebOSTextInputProps::setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* name,
                                  const RawValue& value) {
  ViewProps::setProp(context, hash, name, value);
  BaseTextProps::setProp(context, hash, name, value);
  static auto defaults = WebOSTextInputProps{};
  switch (hash) {
    RAW_SET_PROP_SWITCH_CASE_BASIC(text);
    RAW_SET_PROP_SWITCH_CASE_BASIC(placeholder);
    RAW_SET_PROP_SWITCH_CASE_BASIC(placeholderTextColor);
    RAW_SET_PROP_SWITCH_CASE_BASIC(selectionColor);
    RAW_SET_PROP_SWITCH_CASE_BASIC(secureTextEntry);
    RAW_SET_PROP_SWITCH_CASE_BASIC(editable);
    RAW_SET_PROP_SWITCH_CASE_BASIC(maxLength);
    RAW_SET_PROP_SWITCH_CASE_BASIC(mostRecentEventCount);
    RAW_SET_PROP_SWITCH_CASE_BASIC(autoFocus);
  }
}

static folly::dynamic textPayload(const std::string& text, int eventCount) {
  return folly::dynamic::object("text", text)("eventCount", eventCount);
}

void WebOSTextInputEventEmitter::onChange(const std::string& text, int eventCount) const {
  dispatchEvent("change", textPayload(text, eventCount), RawEvent::Category::Discrete);
}
void WebOSTextInputEventEmitter::onSubmitEditing(const std::string& text, int eventCount) const {
  dispatchEvent("submitEditing", textPayload(text, eventCount), RawEvent::Category::Discrete);
}
void WebOSTextInputEventEmitter::onEndEditing(const std::string& text, int eventCount) const {
  dispatchEvent("endEditing", textPayload(text, eventCount), RawEvent::Category::Discrete);
}

AttributedString webosTextInputDisplayString(const WebOSTextInputProps& props, const std::string& text, bool forMeasure) {
  auto attrs = TextAttributes::defaultTextAttributes();
  attrs.apply(props.textAttributes);
  std::string shown;
  if (!text.empty()) {
    if (props.secureTextEntry) {
      size_t n = 0;
      for (unsigned char ch : text) n += (ch & 0xC0) != 0x80; // UTF-8 code points
      for (size_t i = 0; i < n; ++i) shown += "\xE2\x80\xA2"; // •
    } else {
      shown = text;
    }
  } else if (!props.placeholder.empty()) {
    shown = props.placeholder;
    attrs.foregroundColor = props.placeholderTextColor ? props.placeholderTextColor : colorFromRGBA(128, 128, 128, 255);
  } else if (forMeasure) {
    shown = " "; // an empty field still has one line of height
  }
  AttributedString s;
  AttributedString::Fragment f;
  f.string = shown;
  f.textAttributes = attrs;
  s.appendFragment(std::move(f));
  return s;
}

Size WebOSTextInputShadowNode::measureContent(const LayoutContext& layoutContext, const LayoutConstraints& constraints) const {
  const auto& props = getConcreteProps();
  ParagraphAttributes para;
  para.maximumNumberOfLines = 1;
  float scale = layoutContext.pointScaleFactor > 0 ? layoutContext.pointScaleFactor : 1.0f;
  auto layout = rnwebos::layoutParagraph(webosTextInputDisplayString(props, props.text, true), para,
                                         std::numeric_limits<float>::infinity(), scale);
  return constraints.clamp({std::ceil(layout.width), std::ceil(layout.height)});
}

} // namespace facebook::react
