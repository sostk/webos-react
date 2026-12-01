#include "DialogOverlay.h"
#include "../text/TextLayout.h"
#include <react/renderer/graphics/Color.h>
#include <algorithm>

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
    const auto& s = queue_.front().first;
    // start on the last non-cancel button (the affirmative one, by RN/iOS convention)
    focused_ = int(s.buttons.size()) - 1;
    if (focused_ == s.cancelIndex && focused_ > 0) focused_--;
    return true;
  }
  return false;
}

void DialogOverlay::finish(int index) {
  auto [spec, result] = std::move(queue_.front());
  queue_.erase(queue_.begin());
  open_ = false;
  if (result) result(index);
  adoptPending(); // next queued alert, if any
}

bool DialogOverlay::onKey(uint32_t code) {
  if (!open_) return false;
  const auto& s = queue_.front().first;
  int n = int(s.buttons.size());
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
  const float H = pad + title.height + (s.message.empty() ? 0 : 16 + msg.height) + 40 + bH + pad;
  const float x0 = (1920 - W) / 2, y0 = (1080 - H) / 2;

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
  y += 40;
  float bx = x0 + W - pad - buttonsW; // right-aligned row
  for (size_t i = 0; i < s.buttons.size(); ++i) {
    bool focused = int(i) == focused_;
    bool destructive = std::find(s.destructive.begin(), s.destructive.end(), int(i)) != s.destructive.end();
    float bw = labels[i].width + 2 * bPadX;
    BoxStyle btn;
    btn.width = bw * scale;
    btn.height = bH * scale;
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
