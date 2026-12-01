#include "TextLayout.h"
#include "FontManager.h"
#include <cmath>
#include <limits>

using namespace facebook::react;

namespace rnwebos {
namespace {

constexpr float kDefaultFontSize = 14;

uint32_t nextCodepoint(const std::string& s, size_t& i) {
  auto c = static_cast<unsigned char>(s[i++]);
  if (c < 0x80) return c;
  int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  uint32_t cp = c & (0x3F >> extra);
  while (extra-- > 0 && i < s.size()) cp = (cp << 6) | (static_cast<unsigned char>(s[i++]) & 0x3F);
  return cp;
}

struct Item {         // one codepoint, measured
  PlacedGlyph g;
  float advance;      // points, incl. letterSpacing
  uint32_t cp;
  float ascent, descent, lineHeight; // points
};

FontRequest requestFor(const TextAttributes& a) {
  FontRequest r;
  r.family = a.fontFamily;
  r.weight = a.fontWeight ? int(*a.fontWeight) : 400;
  r.italic = a.fontStyle && *a.fontStyle != FontStyle::Normal;
  return r;
}

} // namespace

TextLayoutResult layoutParagraph(const AttributedString& text, const ParagraphAttributes& para,
                                 float maxWidth, float scale) {
  auto& fm = FontManager::shared();
  if (!(maxWidth > 0) || std::isinf(maxWidth)) maxWidth = std::numeric_limits<float>::max();

  // 1. Shape (one glyph per codepoint; complex-script shaping via HarfBuzz is a later step).
  std::vector<Item> items;
  const auto& frags = text.getFragments();
  for (int fi = 0; fi < int(frags.size()); ++fi) {
    const auto& f = frags[fi];
    if (f.isAttachment()) continue;
    const auto& a = f.textAttributes;
    float size = std::isnan(a.fontSize) ? kDefaultFontSize : a.fontSize;
    if (!std::isnan(a.fontSizeMultiplier)) size *= a.fontSizeMultiplier;
    float px = size * scale;
    int face = fm.resolve(requestFor(a));
    FontMetrics m = fm.metrics(face, px);
    float lh = std::isnan(a.lineHeight) ? m.lineHeight / scale : a.lineHeight;
    float spacing = std::isnan(a.letterSpacing) ? 0 : a.letterSpacing;
    uint32_t prevGlyph = 0;
    int prevFace = -1;
    std::string s = f.string;
    if (a.textTransform == TextTransform::Uppercase)
      for (auto& ch : s) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    else if (a.textTransform == TextTransform::Lowercase)
      for (auto& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    for (size_t i = 0; i < s.size();) {
      uint32_t cp = nextCodepoint(s, i);
      Item it{};
      it.cp = cp;
      it.ascent = m.ascender / scale;
      it.descent = m.descender / scale;
      it.lineHeight = lh;
      if (cp == '\n') { items.push_back(it); prevFace = -1; continue; }
      GlyphInfo gi = fm.glyph(face, cp == '\t' ? ' ' : cp, px);
      float kern = (prevFace == gi.face && prevFace >= 0) ? fm.kerning(gi.face, prevGlyph, gi.glyph, px) : 0;
      if (!items.empty() && items.back().cp != '\n') items.back().advance += kern / scale;
      it.advance = gi.advance / scale + spacing;
      it.g = {gi.face, gi.glyph, 0, px, fi, it.advance};
      items.push_back(it);
      prevGlyph = gi.glyph;
      prevFace = gi.face;
    }
  }

  // 2. Break into lines.
  TextLayoutResult out;
  const int maxLines = para.maximumNumberOfLines > 0 ? para.maximumNumberOfLines : std::numeric_limits<int>::max();
  size_t i = 0;
  float y = 0;
  bool truncated = false;
  while (i < items.size() || (items.empty() && out.lines.empty())) {
    if (int(out.lines.size()) == maxLines) { truncated = i < items.size(); break; }
    size_t start = i, lastBreak = std::string::npos;
    float w = 0;
    while (i < items.size() && items[i].cp != '\n') {
      if (w + items[i].advance > maxWidth && i > start) break;
      if (items[i].cp == ' ') lastBreak = i;
      w += items[i].advance;
      ++i;
    }
    size_t end = i; // exclusive
    bool newline = i < items.size() && items[i].cp == '\n';
    if (!newline && i < items.size() && lastBreak != std::string::npos && lastBreak > start) {
      end = lastBreak;  // wrap at the last space; it is consumed
      i = lastBreak + 1;
    } else if (newline) {
      i++;
    }
    TextLine line;
    float asc = 0, desc = 0, lh = 0;
    float x = 0;
    for (size_t k = start; k < end; ++k) {
      PlacedGlyph g = items[k].g;
      g.x = x;
      g.advance = items[k].advance;
      x += items[k].advance;
      line.glyphs.push_back(g);
      asc = std::max(asc, items[k].ascent);
      desc = std::max(desc, items[k].descent);
      lh = std::max(lh, items[k].lineHeight);
    }
    if (start == end) { // empty line: use the metrics of what's around it
      const Item& ref = items.empty() ? Item{{}, 0, 0, kDefaultFontSize * 0.8f, kDefaultFontSize * 0.2f, kDefaultFontSize * 1.2f}
                                       : items[std::min(start, items.size() - 1)];
      asc = ref.ascent; desc = ref.descent; lh = ref.lineHeight;
    }
    // trailing spaces don't count towards the width
    while (!line.glyphs.empty() && end > start && items[end - 1].cp == ' ') { x -= items[end - 1].advance; --end; line.glyphs.pop_back(); }
    line.width = x;
    line.height = std::max(lh, asc + desc);
    line.top = y;
    line.baseline = y + (line.height - (asc + desc)) / 2 + asc;
    y += line.height;
    out.width = std::max(out.width, line.width);
    out.lines.push_back(std::move(line));
    if (items.empty()) break;
  }

  // 3. Tail ellipsis on the last visible line.
  if (truncated && para.ellipsizeMode != EllipsizeMode::Clip && !out.lines.empty()) {
    TextLine& last = out.lines.back();
    PlacedGlyph ref = last.glyphs.empty()
        ? PlacedGlyph{fm.resolve({}), 0, 0, kDefaultFontSize * scale, 0, 0} : last.glyphs.back();
    GlyphInfo dots = fm.glyph(ref.face, 0x2026, ref.pixelSize);
    float dw = dots.advance / scale;
    float limit = std::min(maxWidth, std::max(last.width + dw, dw));
    while (!last.glyphs.empty() && last.glyphs.back().x + last.glyphs.back().advance + dw > limit) last.glyphs.pop_back();
    float x = last.glyphs.empty() ? 0 : last.glyphs.back().x + last.glyphs.back().advance;
    last.glyphs.push_back({dots.face, dots.glyph, x, ref.pixelSize, ref.fragment, dw});
    last.width = x + dw;
    out.width = std::max(out.width, last.width);
  }
  out.height = y;
  return out;
}

} // namespace rnwebos
