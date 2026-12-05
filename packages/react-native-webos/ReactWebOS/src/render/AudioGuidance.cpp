#include "AudioGuidance.h"
#include <react/renderer/components/text/ParagraphShadowNode.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/components/view/accessibilityPropsConversions.h>
#include <react/renderer/core/ConcreteState.h>
#include <cstring>
#include <utility>

using namespace facebook::react;

namespace rnwebos {

namespace {

const ViewProps* viewProps(const HostView& v) {
  return v.view.props ? static_cast<const ViewProps*>(v.view.props.get()) : nullptr;
}

bool hidden(const ViewProps& p) {
  return p.accessibilityElementsHidden || p.importantForAccessibility == ImportantForAccessibility::NoHideDescendants;
}

std::string trim(std::string s) {
  size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
  if (a == std::string::npos) return {};
  s = s.substr(a, b - a + 1);
  for (char& c : s) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
  return s;
}

void append(std::string& out, const std::string& part) {
  std::string t = trim(part);
  if (t.empty()) return;
  if (!out.empty()) out += ", ";
  out += t;
}

// the text and labels inside a view (its own label stands for all of it)
void collectText(const ViewTree& tree, const HostView& node, std::string& out, int depth = 0) {
  const ViewProps* p = viewProps(node);
  if (!p || depth > 64 || hidden(*p)) return;
  if (!p->accessibilityLabel.empty()) { append(out, p->accessibilityLabel); return; }
  if (node.view.state && std::strcmp(node.view.componentName, "Paragraph") == 0) {
    auto state = std::static_pointer_cast<const ConcreteState<ParagraphState>>(node.view.state);
    append(out, state->getData().attributedString.getString());
    return;
  }
  for (Tag t : node.children)
    if (const HostView* c = tree.find(t)) collectText(tree, *c, out, depth + 1);
}

// role (the newer `role` first) -> the word spoken; nothing for roles that only group or lay out
const char* roleWord(const ViewProps& p) {
  static const std::pair<const char*, const char*> kWords[] = {
      {"button", "button"}, {"imagebutton", "button"}, {"togglebutton", "toggle button"},
      {"link", "link"}, {"checkbox", "checkbox"}, {"radio", "radio button"}, {"switch", "switch"},
      {"tab", "tab"}, {"header", "heading"}, {"heading", "heading"}, {"image", "image"}, {"img", "image"},
      {"menuitem", "menu item"}, {"adjustable", "slider"}, {"slider", "slider"}, {"search", "search field"},
      {"searchbox", "search field"}, {"combobox", "combo box"}, {"dropdownlist", "drop-down list"},
      {"progressbar", "progress bar"}, {"spinbutton", "spin button"}, {"option", "option"},
      {"keyboardkey", "key"}, {"alert", "alert"}, {"timer", "timer"},
  };
  std::string role = p.role != Role::None ? toString(p.role) : p.accessibilityRole;
  for (const auto& [name, word] : kWords)
    if (role == name) return word;
  return nullptr;
}

} // namespace

namespace {

void appendState(std::string& out, const ViewProps& p) {
  const auto& s = p.accessibilityState;
  if (!s) return;
  if (s->disabled) append(out, "disabled");
  if (s->selected) append(out, "selected");
  if (s->checked == AccessibilityState::Checked) append(out, "checked");
  else if (s->checked == AccessibilityState::Unchecked) append(out, "not checked");
  else if (s->checked == AccessibilityState::Mixed) append(out, "partially checked");
  if (s->expanded) append(out, *s->expanded ? "expanded" : "collapsed");
  if (s->busy) append(out, "busy");
}

} // namespace

std::string describeForSpeech(const ViewTree& tree, Tag tag) {
  const HostView* node = tree.find(tag);
  const ViewProps* p = node ? viewProps(*node) : nullptr;
  if (!p) return {};
  std::string out;
  collectText(tree, *node, out);
  const auto& v = p->accessibilityValue;
  if (v.text && !v.text->empty()) append(out, *v.text);
  else if (v.now) append(out, std::to_string(*v.now) + (v.max ? " of " + std::to_string(*v.max) : ""));
  if (const char* role = roleWord(*p)) append(out, role);
  appendState(out, *p);
  append(out, p->accessibilityHint);
  return out;
}

std::string stateForSpeech(const ViewTree& tree, Tag tag) {
  const HostView* node = tree.find(tag);
  const ViewProps* p = node ? viewProps(*node) : nullptr;
  std::string out;
  if (p) appendState(out, *p);
  return out;
}

} // namespace rnwebos
