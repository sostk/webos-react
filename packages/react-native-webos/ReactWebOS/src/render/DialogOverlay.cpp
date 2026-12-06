#include "DialogOverlay.h"
#include "AudioGuidance.h"
#include "../text/TextLayout.h"
#include <react/renderer/graphics/Color.h>
#include <algorithm>
#include <limits>

using namespace facebook::react;

namespace rnwebos {

void DialogOverlay::request(DialogSpec spec, DialogResult result) {
  if (spec.buttons.empty()) spec.buttons.push_back("OK");
  std::lock_guard lock(mutex_);
  pending_.emplace_back(std::move(spec), std::move(result));
}

bool DialogOverlay::adoptPending() {
  {
    std::lock_guard lock(mutex_);
    for (auto& p : pending_) queue_.push_back(std::move(p));
    pending_.clear();
  }
  if (!open_ && !queue_.empty()) {
    open_ = true;
    ++serial_;
    const auto& s = queue_.front().first;
    focused_ = affirmative(); // the affirmative button, by RN/iOS convention
    text_ = s.text;
    fieldFocused_ = s.prompt;
    if (s.prompt) setEditing(true); // a prompt opens ready to type
    return true;
  }
  return false;
}

std::string DialogOverlay::speech(bool intro) const {
  if (!open_ || queue_.empty()) return {};
  const DialogSpec& s = queue_.front().first;
  std::string out;
  auto add = [&](const std::string& t) {
    if (t.empty()) return;
    if (!out.empty()) out += ", ";
    out += t;
  };
  if (intro) { add(s.title); add(s.message); }
  if (fieldFocused_) {
    add(s.secure ? std::string() : text_);
    add(speechWord(s.secure ? "password field" : "text field"));
  } else if (focused_ >= 0 && size_t(focused_) < s.buttons.size()) {
    add(s.buttons[size_t(focused_)]);
    add(speechWord("button"));
  }
  return out;
}

int DialogOverlay::affirmative() const {
  const auto& s = queue_.front().first;
  int i = int(s.buttons.size()) - 1;
  if (i == s.cancelIndex && i > 0) i--;
  return i;
}

void DialogOverlay::setEditing(bool on) {
  if (editing_ == on) return;
  editing_ = on;
  if (keyboard_) keyboard_(on);
}

void DialogOverlay::finish(int index) {
  setEditing(false);
  auto [spec, result] = std::move(queue_.front());
  queue_.erase(queue_.begin());
  open_ = false;
  std::string text = spec.prompt ? std::move(text_) : std::string();
  text_.clear();
  if (result) result(index, text);
  adoptPending(); // next queued alert, if any
}

bool DialogOverlay::onText(const std::string& utf8) {
  if (!isEditing()) return false;
  for (char c : utf8)
    if (c != '\n' && c != '\r') text_ += c;
  return true;
}

bool DialogOverlay::onPointer(float x, float y, bool click) {
  if (!open_) return false;
  for (size_t i = 0; i < buttonRects_.size(); ++i) {
    if (!buttonRects_[i].contains(x, y)) continue;
    bool changed = focused_ != int(i) || fieldFocused_;
    focused_ = int(i);
    if (fieldFocused_) {
      if (editing_) setEditing(false);
      fieldFocused_ = false;
    }
    if (click) {
      finish(int(i));
      return true;
    }
    return changed;
  }
  if (queue_.front().first.prompt && fieldRect_.contains(x, y)) {
    bool changed = !fieldFocused_;
    fieldFocused_ = true;
    if (click && !editing_) {
      setEditing(true);
      return true;
    }
    return changed;
  }
  // a click on neither: OK with the pointer shown is a click wherever the pointer is, so it does
  // what the OK key does (the highlighted button), as the viewer expects from what they see
  if (click) return onKey(13);
  return false;
}

bool DialogOverlay::onKey(uint32_t code) {
  if (!open_) return false;
  const auto& s = queue_.front().first;
  int n = int(s.buttons.size());
  if (editing_) { // the keyboard panel owns the remote
    switch (code) {
      case 8: // backspace: a whole UTF-8 code point
        if (!text_.empty()) {
          size_t i = text_.size() - 1;
          while (i > 0 && (static_cast<unsigned char>(text_[i]) & 0xC0) == 0x80) --i;
          text_.erase(i);
        }
        break;
      case 13: finish(affirmative()); break; // Enter: confirm
      case 461: setEditing(false); break;    // BACK: keyboard down, the dialog stays
      default: break;
    }
    return true;
  }
  if (s.prompt) {
    if (code == 38 && !fieldFocused_) { fieldFocused_ = true; return true; }   // up: the field
    if (code == 40 && fieldFocused_) { fieldFocused_ = false; return true; }   // down: the buttons
    if (fieldFocused_) {
      if (code == 13) setEditing(true);
      else if (code == 461) { if (s.cancelIndex >= 0) finish(s.cancelIndex); else if (s.cancelable) finish(-1); }
      return true;
    }
  }
  switch (code) {
    case 37: focused_ = std::max(0, focused_ - 1); break;          // left
    case 39: focused_ = std::min(n - 1, focused_ + 1); break;      // right
    case 13: finish(focused_); break;                              // OK
    case 461:                                                      // BACK
      if (s.cancelIndex >= 0) finish(s.cancelIndex);
      else if (s.cancelable) finish(-1);
      break;
    default: break; // everything else is swallowed while the dialog is up
  }
  return true;
}

static AttributedString styled(const std::string& text, float size, FontWeight weight, SharedColor color) {
  auto attrs = TextAttributes::defaultTextAttributes();
  attrs.fontSize = size;
  attrs.fontWeight = weight;
  attrs.foregroundColor = color;
  AttributedString s;
  AttributedString::Fragment f;
  f.string = text;
  f.textAttributes = attrs;
  s.appendFragment(std::move(f));
  return s;
}

static RGBA rgba(uint8_t r, uint8_t g, uint8_t b, float a = 1) { return {r / 255.f, g / 255.f, b / 255.f, a}; }

void DialogOverlay::paint(GLPainter& painter, int fbW, int fbH, float scale) {
  if (!open_) return;
  const auto& s = queue_.front().first;
  ParagraphAttributes para;
  // backdrop
  BoxStyle dim;
  dim.width = float(fbW);
  dim.height = float(fbH);
  dim.fill = rgba(0, 0, 0, 0.6f);
  painter.drawBox(mat4Identity(), dim);

  const float W = 960, pad = 48;
  auto title = layoutParagraph(styled(s.title, 40, FontWeight::Bold, colorFromRGBA(255, 255, 255, 255)), para, W - 2 * pad, scale);
  auto msg = layoutParagraph(styled(s.message, 28, FontWeight::Regular, colorFromRGBA(200, 210, 222, 255)), para, W - 2 * pad, scale);
  std::vector<TextLayoutResult> labels;
  float buttonsW = 0;
  const float bPadX = 36, bH = 72, gap = 20;
  for (const auto& b : s.buttons) {
    labels.push_back(layoutParagraph(styled(b, 28, FontWeight::Weight600, colorFromRGBA(255, 255, 255, 255)), para, W, scale));
    buttonsW += labels.back().width + 2 * bPadX;
  }
  buttonsW += gap * float(s.buttons.size() - 1);
  const float fieldH = 72, fieldGap = 28;
  const float H = pad + title.height + (s.message.empty() ? 0 : 16 + msg.height) + (s.prompt ? fieldGap + fieldH : 0) +
                  40 + bH + pad;
  // centred; above the TV keyboard panel (the bottom ~40% of the screen) while it is up
  const float x0 = (1920 - W) / 2, y0 = editing_ ? std::max(40.0f, std::min((1080 - H) / 2, 620 - H)) : (1080 - H) / 2;

  BoxStyle panel;
  panel.width = W * scale;
  panel.height = H * scale;
  panel.fill = rgba(28, 37, 48);
  for (float& r : panel.radii) r = 24 * scale;
  painter.drawBox(mat4Translate(x0 * scale, y0 * scale), panel);

  auto drawText = [&](const TextLayoutResult& t, const AttributedString& str, float x, float y) {
    std::vector<GLPainter::GlyphQuad> q;
    const auto& frags = str.getFragments();
    for (const auto& line : t.lines)
      for (const auto& g : line.glyphs) {
        auto cc = colorComponentsFromColor(frags[g.fragment].textAttributes.foregroundColor);
        q.push_back({g.face, g.glyph, g.pixelSize, (x + g.x + g.dx) * scale, (y + line.baseline - g.dy) * scale,
                     {cc.red, cc.green, cc.blue, cc.alpha}});
      }
    painter.drawGlyphs(mat4Identity(), q, 1);
  };
  float y = y0 + pad;
  drawText(title, styled(s.title, 40, FontWeight::Bold, colorFromRGBA(255, 255, 255, 255)), x0 + pad, y);
  y += title.height;
  if (!s.message.empty()) {
    y += 16;
    drawText(msg, styled(s.message, 28, FontWeight::Regular, colorFromRGBA(200, 210, 222, 255)), x0 + pad, y);
    y += msg.height;
  }
  if (s.prompt) {
    y += fieldGap;
    const float fw = W - 2 * pad, fx = x0 + pad, inset = 20;
    BoxStyle field;
    field.width = fw * scale;
    field.height = fieldH * scale;
    field.fill = rgba(16, 22, 30);
    for (float& r : field.radii) r = 12 * scale;
    for (float& w : field.borderWidths) w = 3 * scale;
    field.border = fieldFocused_ ? rgba(97, 218, 251) : rgba(45, 58, 74);
    painter.drawBox(mat4Translate(fx * scale, y * scale), field);
    fieldRect_ = {fx, y, fw, fieldH};
    // the text and, while editing, a caret after it (a sentinel fragment marks where)
    std::string shown;
    if (s.secure) { for (unsigned char c : text_) if ((c & 0xC0) != 0x80) shown += "\xE2\x80\xA2"; }
    else shown = text_;
    AttributedString str = styled(shown, 30, FontWeight::Regular, colorFromRGBA(232, 238, 245, 255));
    AttributedString::Fragment mark;
    mark.string = "|";
    mark.textAttributes = str.getFragments().empty() ? TextAttributes::defaultTextAttributes() : str.getFragments().front().textAttributes;
    mark.textAttributes.fontSize = 30;
    const int sentinel = int(str.getFragments().size());
    str.appendFragment(std::move(mark));
    ParagraphAttributes one;
    one.maximumNumberOfLines = 1;
    auto t = layoutParagraph(str, one, std::numeric_limits<float>::infinity(), scale);
    float caretX = 0, lineH = t.lines.empty() ? 36 : t.lines[0].height;
    std::vector<GLPainter::GlyphQuad> q;
    for (const auto& line : t.lines)
      for (const auto& g : line.glyphs) if (g.fragment == sentinel) caretX = g.x;
    float room = fw - 2 * inset, sx = caretX > room ? room - caretX : 0; // keep the caret in view
    float ty = y + (fieldH - lineH) / 2;
    for (const auto& line : t.lines)
      for (const auto& g : line.glyphs) {
        if (g.fragment == sentinel) continue;
        float gx = fx + inset + sx + g.x + g.dx;
        if (gx < fx + inset - 1) continue; // scrolled out on the left
        q.push_back({g.face, g.glyph, g.pixelSize, gx * scale, (ty + line.baseline - g.dy) * scale, {0.91f, 0.93f, 0.96f, 1}});
      }
    painter.drawGlyphs(mat4Identity(), q, 1);
    if (editing_) {
      BoxStyle caret;
      caret.width = std::max(2.0f, 2 * scale);
      caret.height = lineH * 0.8f * scale;
      caret.fill = rgba(97, 218, 251);
      painter.drawBox(mat4Translate((fx + inset + sx + caretX) * scale, (ty + lineH * 0.1f) * scale), caret);
    }
    y += fieldH;
  }
  y += 40;
  float bx = x0 + W - pad - buttonsW; // right-aligned row
  buttonRects_.clear();
  for (size_t i = 0; i < s.buttons.size(); ++i) {
    bool focused = int(i) == focused_ && !fieldFocused_;
    bool destructive = std::find(s.destructive.begin(), s.destructive.end(), int(i)) != s.destructive.end();
    float bw = labels[i].width + 2 * bPadX;
    BoxStyle btn;
    btn.width = bw * scale;
    btn.height = bH * scale;
    buttonRects_.push_back({bx, y, bw, bH});
    for (float& r : btn.radii) r = 14 * scale;
    btn.fill = focused ? (destructive ? rgba(230, 57, 70) : rgba(97, 218, 251)) : rgba(45, 58, 74);
    painter.drawBox(mat4Translate(bx * scale, y * scale), btn);
    SharedColor tc = focused ? colorFromRGBA(11, 16, 22, 255)
                   : destructive ? colorFromRGBA(255, 120, 130, 255) : colorFromRGBA(255, 255, 255, 255);
    auto label = styled(s.buttons[i], 28, FontWeight::Weight600, tc);
    drawText(labels[i], label, bx + bPadX, y + (bH - labels[i].height) / 2);
    bx += bw + gap;
  }
}

} // namespace rnwebos
