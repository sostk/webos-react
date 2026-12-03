// <TextInput> on webOS: the `WebOSTextInput` host component.
// Props = view props + text style (RN's BaseTextProps) + input props. The renderer owns the edited
// text while the TV keyboard is up and reports changes with an event count, so JS can control the
// value with React Native's usual mostRecentEventCount protocol.
#pragma once
#include <react/renderer/attributedstring/AttributedString.h>
#include <react/renderer/components/text/BaseTextProps.h>
#include <react/renderer/core/LayoutConstraints.h>
#include <react/renderer/core/LayoutContext.h>
#include <react/renderer/components/view/ConcreteViewShadowNode.h>
#include <react/renderer/components/view/ViewEventEmitter.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/core/ConcreteComponentDescriptor.h>

namespace facebook::react {

extern const char WebOSTextInputComponentName[];

class WebOSTextInputProps final : public ViewProps, public BaseTextProps {
 public:
  WebOSTextInputProps() = default;
  WebOSTextInputProps(const PropsParserContext& context, const WebOSTextInputProps& sourceProps,
                      const RawProps& rawProps);
  void setProp(const PropsParserContext& context, RawPropsPropNameHash hash, const char* propName,
               const RawValue& value);

  std::string text;
  std::string placeholder;
  SharedColor placeholderTextColor;
  SharedColor selectionColor; // caret and (translucent) selection highlight
  bool secureTextEntry{false};
  bool editable{true};
  int maxLength{0}; // 0 = unlimited
  int mostRecentEventCount{0};
  bool autoFocus{false};
  bool multiline{false};
  int numberOfLines{0};            // multiline: height of this many lines (0: grows with the text)
  // What Enter does while editing: "blurAndSubmit" (single-line default), "submit" (keyboard stays
  // up), "newline" (multiline default). Resolved by TextInput.webos.js.
  std::string submitBehavior;
};

class WebOSTextInputEventEmitter : public ViewEventEmitter {
 public:
  using ViewEventEmitter::ViewEventEmitter;
  void onChange(const std::string& text, int eventCount) const;
  void onSubmitEditing(const std::string& text, int eventCount) const;
  void onEndEditing(const std::string& text, int eventCount) const;
  // start/end in UTF-16 code units, as JS counts them
  void onSelectionChange(int start, int end) const;
};

class WebOSTextInputShadowNode final
    : public ConcreteViewShadowNode<WebOSTextInputComponentName, WebOSTextInputProps, WebOSTextInputEventEmitter> {
 public:
  using ConcreteViewShadowNode::ConcreteViewShadowNode;
  static ShadowNodeTraits BaseTraits() {
    auto traits = ConcreteViewShadowNode::BaseTraits();
    traits.set(ShadowNodeTraits::Trait::LeafYogaNode);
    traits.set(ShadowNodeTraits::Trait::MeasurableYogaNode);
    return traits;
  }
  // Single line: content width of the text (or placeholder), height of one line. Multiline: the
  // text wrapped to the available width; numberOfLines lines high when set.
  Size measureContent(const LayoutContext& layoutContext, const LayoutConstraints& layoutConstraints) const override;
};

using WebOSTextInputComponentDescriptor = ConcreteComponentDescriptor<WebOSTextInputShadowNode>;

// Shared by measurement and painting: the attributed string a WebOSTextInput shows.
AttributedString webosTextInputDisplayString(const WebOSTextInputProps& props, const std::string& text,
                                             bool forMeasure);
// The text as shown (bullets when secure, no placeholder) followed by a one-character sentinel
// fragment, the last one: laid out, the sentinel's glyph marks where the caret goes (after
// trailing spaces, on the new line after a trailing newline, at the logical end in RTL text).
AttributedString webosTextInputCaretString(const WebOSTextInputProps& props, const std::string& text);

} // namespace facebook::react
