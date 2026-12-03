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
      autoFocus(convertRawProp(c, r, "autoFocus", s.autoFocus, false)),
      multiline(convertRawProp(c, r, "multiline", s.multiline, false)),
      numberOfLines(convertRawProp(c, r, "numberOfLines", s.numberOfLines, 0)),
      submitBehavior(convertRawProp(c, r, "submitBehavior", s.submitBehavior, {})) {}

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
    RAW_SET_PROP_SWITCH_CASE_BASIC(multiline);
    RAW_SET_PROP_SWITCH_CASE_BASIC(numberOfLines);
    RAW_SET_PROP_SWITCH_CASE_BASIC(submitBehavior);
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
void WebOSTextInputEventEmitter::onSelectionChange(int start, int end) const {
  dispatchEvent("selectionChange", folly::dynamic::object("selection", folly::dynamic::object("start", start)("end", end)),
                RawEvent::Category::Discrete);
}

static std::string shownText(const WebOSTextInputProps& props, const std::string& text) {
  if (!props.secureTextEntry) return text;
  std::string shown;
  size_t n = 0;
  for (unsigned char ch : text) n += (ch & 0xC0) != 0x80; // UTF-8 code points
  for (size_t i = 0; i < n; ++i) shown += "\xE2\x80\xA2"; // •
  return shown;
}

AttributedString webosTextInputCaretString(const WebOSTextInputProps& props, const std::string& text) {
  auto attrs = TextAttributes::defaultTextAttributes();
  attrs.apply(props.textAttributes);
  AttributedString s;
  if (!text.empty()) {
    AttributedString::Fragment f;
    f.string = shownText(props, text);
    f.textAttributes = attrs;
    s.appendFragment(std::move(f));
  }
  AttributedString::Fragment caret;
  caret.string = "|";
  caret.textAttributes = attrs;
  s.appendFragment(std::move(caret));
  return s;
}

AttributedString webosTextInputDisplayString(const WebOSTextInputProps& props, const std::string& text, bool forMeasure) {
  auto attrs = TextAttributes::defaultTextAttributes();
  attrs.apply(props.textAttributes);
  std::string shown;
  if (!text.empty()) {
    shown = shownText(props, text);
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
  para.maximumNumberOfLines = props.multiline ? 0 : 1;
  float scale = layoutContext.pointScaleFactor > 0 ? layoutContext.pointScaleFactor : 1.0f;
  float wrap = props.multiline ? constraints.maximumSize.width : std::numeric_limits<float>::infinity();
  auto layout = rnwebos::layoutParagraph(webosTextInputDisplayString(props, props.text, true), para, wrap, scale);
  float height = layout.height;
  if (props.multiline && props.numberOfLines > 0) {
    float line = layout.lines.empty() ? height : layout.lines.front().height;
    height = line * props.numberOfLines;
  }
  float width = props.multiline && std::isfinite(wrap) ? wrap : layout.width;
  return constraints.clamp({std::ceil(width), std::ceil(height)});
}

} // namespace facebook::react
