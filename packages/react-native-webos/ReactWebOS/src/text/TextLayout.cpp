#include <chrono>
#include "TextLayout.h"
#include "FontManager.h"
#include <SheenBidi/SheenBidi.h>
#include <algorithm>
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
  uint8_t level = 0, base = 0;       // bidi level, and its paragraph's base level
  int source = 0;                    // code point index over all fragments
};

FontRequest requestFor(const TextAttributes& a) {
  FontRequest r;
  r.family = a.fontFamily;
  r.weight = a.fontWeight ? int(*a.fontWeight) : 400;
  r.italic = a.fontStyle && *a.fontStyle != FontStyle::Normal;
  return r;
}

// Bidi levels per code point (UAX #9, rules P1-I2) and each paragraph's base level.
void bidiLevels(const std::u32string& text, uint8_t baseRequest, std::vector<uint8_t>& levels,
                std::vector<uint8_t>& bases) {
  levels.assign(text.size(), 0);
  bases.assign(text.size(), 0);
  if (text.empty()) return;
  SBCodepointSequence seq{SBStringEncodingUTF32, (void*)text.data(), text.size()};
  SBAlgorithmRef alg = SBAlgorithmCreate(&seq);
  if (!alg) return;
  for (SBUInteger off = 0; off < text.size();) {
    SBUInteger len = 0, sep = 0;
    SBAlgorithmGetParagraphBoundary(alg, off, text.size() - off, &len, &sep);
    if (len == 0) break;
    SBParagraphRef par = SBAlgorithmCreateParagraph(alg, off, len, baseRequest);
    if (par) {
      const SBLevel* lv = SBParagraphGetLevelsPtr(par);
      uint8_t base = SBParagraphGetBaseLevel(par);
      for (SBUInteger i = 0; i < len; ++i) { levels[off + i] = lv[i]; bases[off + i] = base; }
      SBParagraphRelease(par);
    }
    off += len;
  }
  SBAlgorithmRelease(alg);
}

// Rule L2: from the highest level down to the lowest odd one, reverse every run at that level or
// above. Clusters move whole (their glyphs keep the shaper's order); then x follows display order.
void reorderLine(TextLine& line) {
  auto& gs = line.glyphs;
  std::vector<std::pair<size_t, size_t>> units;
  for (size_t i = 0; i < gs.size();) {
    size_t j = i + 1;
    while (j < gs.size() && !gs[j].clusterStart) ++j;
    units.push_back({i, j});
    i = j;
  }
  uint8_t maxL = 0, minL = 255;
  for (auto& u : units) { maxL = std::max(maxL, gs[u.first].level); minL = std::min(minL, gs[u.first].level); }
  if (maxL > 0) {
    int lowestOdd = (minL & 1) ? minL : minL + 1;
    for (int L = maxL; L >= lowestOdd; --L)
      for (size_t i = 0; i < units.size();) {
        if (gs[units[i].first].level < L) { ++i; continue; }
        size_t j = i;
        while (j < units.size() && gs[units[j].first].level >= L) ++j;
        std::reverse(units.begin() + long(i), units.begin() + long(j));
        i = j;
      }
    std::vector<PlacedGlyph> out;
    out.reserve(gs.size());
    for (auto& u : units)
      for (size_t k = u.first; k < u.second; ++k) out.push_back(gs[k]);
    gs.swap(out);
  }
  float x = 0;
  for (auto& g : gs) { g.x = x; x += g.advance; }
}

} // namespace

static TextLayoutResult layoutParagraphImpl(const AttributedString& text, const ParagraphAttributes& para,
                                 float maxWidth, float scale) {
  auto& fm = FontManager::shared();
  if (!(maxWidth > 0) || std::isinf(maxWidth)) maxWidth = std::numeric_limits<float>::max();

  // 0. Code points of every fragment, and their bidi levels over the whole text.
  const auto& frags = text.getFragments();
  std::vector<std::vector<uint32_t>> fragCps(frags.size());
  std::vector<size_t> fragOffset(frags.size(), 0);
  std::u32string all;
  for (int fi = 0; fi < int(frags.size()); ++fi) {
    const auto& f = frags[fi];
    fragOffset[fi] = all.size();
    if (f.isAttachment()) continue;
    std::string s = f.string;
    const auto& a = f.textAttributes;
    if (a.textTransform == TextTransform::Uppercase)
      for (auto& ch : s) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    else if (a.textTransform == TextTransform::Lowercase)
      for (auto& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    for (size_t i = 0; i < s.size();) fragCps[fi].push_back(nextCodepoint(s, i));
    for (uint32_t cp : fragCps[fi]) all.push_back(char32_t(cp));
  }
  uint8_t baseRequest = SBLevelDefaultLTR; // natural: the first strong character decides (P2-P3)
  if (!frags.empty() && frags.front().textAttributes.baseWritingDirection) {
    auto d = *frags.front().textAttributes.baseWritingDirection;
    if (d == WritingDirection::RightToLeft) baseRequest = 1;
    else if (d == WritingDirection::LeftToRight) baseRequest = 0;
  }
  std::vector<uint8_t> levels, bases;
  bidiLevels(all, baseRequest, levels, bases);

  // 1. Shape runs of one face and one direction (HarfBuzz; FreeType glyphs and kerning without it).
  std::vector<Item> items;
  for (int fi = 0; fi < int(frags.size()); ++fi) {
    const auto& f = frags[fi];
    if (f.isAttachment()) continue;
    const auto& a = f.textAttributes;
    const size_t off = fragOffset[fi];
    float size = std::isnan(a.fontSize) ? kDefaultFontSize : a.fontSize;
    if (!std::isnan(a.fontSizeMultiplier)) size *= a.fontSizeMultiplier;
    float px = size * scale;
    int face = fm.resolve(requestFor(a));
    FontMetrics m = fm.metrics(face, px);
    float lh = std::isnan(a.lineHeight) ? m.lineHeight / scale : a.lineHeight;
    float spacing = std::isnan(a.letterSpacing) ? 0 : a.letterSpacing;
    const std::vector<uint32_t>& cps = fragCps[fi];
    auto metricsItem = [&](uint32_t cp, size_t k) {
      Item it{};
      it.cp = cp;
      it.source = int(off + k);
      it.level = levels[off + k];
      it.base = bases[off + k];
      it.ascent = m.ascender / scale;
      it.descent = m.descender / scale;
      it.lineHeight = lh;
      return it;
    };
    // the face that will draw each code point (script fallback); spaces stay with their neighbours
    std::vector<int> faces(cps.size(), face);
    for (size_t k = 0; k < cps.size(); ++k) {
      if (cps[k] == '\n') { faces[k] = -1; continue; }
      if (cps[k] == ' ' || cps[k] == '\t') { faces[k] = k > 0 && faces[k - 1] >= 0 ? faces[k - 1] : face; continue; }
      faces[k] = fm.glyph(face, cps[k], px).face;
    }
    uint32_t prevGlyph = 0;
    int prevFace = -1;
    for (size_t start = 0; start < cps.size();) {
      if (cps[start] == '\n') { items.push_back(metricsItem('\n', start)); prevFace = -1; ++start; continue; }
      size_t end = start;
      const uint8_t level = levels[off + start];
      while (end < cps.size() && cps[end] != '\n' && faces[end] == faces[start] && levels[off + end] == level) ++end;
      const bool rtl = level & 1;
      std::u32string run;
      for (size_t k = start; k < end; ++k) run.push_back(cps[k] == '\t' ? U' ' : char32_t(cps[k]));
      std::vector<ShapedGlyph> shaped;
      if (fm.shape(faces[start], run, px, shaped, rtl)) {
        // right-to-left glyphs come in display order: back to logical order, a cluster's glyphs
        // kept together and in the shaper's order (lines break and reorder by cluster)
        if (rtl) std::stable_sort(shaped.begin(), shaped.end(),
                                  [](const ShapedGlyph& x, const ShapedGlyph& y) { return x.cluster < y.cluster; });
        uint32_t lastCluster = UINT32_MAX;
        for (const auto& sg : shaped) {
          bool clusterStart = sg.cluster != lastCluster;
          lastCluster = sg.cluster;
          // only a cluster's first glyph carries its code point: lines never break inside a cluster
          size_t k = start + std::min<size_t>(sg.cluster, run.size() - 1);
          uint32_t cp = cps[k];
          Item it = metricsItem(clusterStart ? cp : 0, k);
          it.advance = sg.xAdvance / scale + (clusterStart ? spacing : 0);
          it.g = {faces[start], sg.glyph, 0, px, fi, it.advance, sg.xOffset / scale, sg.yOffset / scale};
          if (sg.glyph == 0 && (cp == ' ' || cp == '\t' || cp == 0xA0)) {
            // some script fonts (LG's Arabic one) have no space glyph: take it from the primary face
            GlyphInfo sp = fm.glyph(face, ' ', px);
            it.advance = sp.advance / scale + spacing;
            it.g = {sp.face, sp.glyph, 0, px, fi, it.advance};
          }
          items.push_back(it);
        }
      } else { // no HarfBuzz: one glyph per code point, FreeType kerning
        for (size_t k = start; k < end; ++k) {
          Item it = metricsItem(cps[k], k);
          GlyphInfo gi = fm.glyph(face, cps[k] == '\t' ? ' ' : cps[k], px);
          float kern = (prevFace == gi.face && prevFace >= 0) ? fm.kerning(gi.face, prevGlyph, gi.glyph, px) : 0;
          if (!items.empty() && items.back().cp != '\n') items.back().advance += kern / scale;
          it.advance = gi.advance / scale + spacing;
          it.g = {gi.face, gi.glyph, 0, px, fi, it.advance};
          items.push_back(it);
          prevGlyph = gi.glyph;
          prevFace = gi.face;
        }
      }
      start = end;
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
      if (w + items[i].advance > maxWidth && i > start && items[i].cp != 0) break;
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
      g.source = items[k].source;
      g.level = items[k].level;
      g.clusterStart = items[k].cp != 0;
      g.x = x;
      g.advance = items[k].advance;
      x += items[k].advance;
      line.glyphs.push_back(g);
      asc = std::max(asc, items[k].ascent);
      desc = std::max(desc, items[k].descent);
      lh = std::max(lh, items[k].lineHeight);
    }
    if (start < items.size()) line.rtl = items[start].base & 1;
    if (start == end) { // empty line: use the metrics of what's around it
      const Item& ref = items.empty() ? Item{{}, 0, 0, kDefaultFontSize * 0.8f, kDefaultFontSize * 0.2f, kDefaultFontSize * 1.2f}
                                       : items[std::min(start, items.size() - 1)];
      asc = ref.ascent; desc = ref.descent; lh = ref.lineHeight;
    }
    // the space a wrap consumed, or the newline: after the glyphs, not drawn
    if (i > end && (items[i - 1].cp == '\n' || items[i - 1].cp == ' ')) line.breakIndex = items[i - 1].source;
    // trailing spaces don't count towards the width (the caret still steps over them)
    while (!line.glyphs.empty() && end > start && items[end - 1].cp == ' ') {
      x -= items[end - 1].advance;
      line.trailing.insert(line.trailing.begin(), items[end - 1].advance);
      line.trailingStart = items[end - 1].source;
      --end;
      line.glyphs.pop_back();
    }
    line.sourceStart = start < items.size() ? items[start].source : int(all.size());
    line.sourceEnd = i < items.size() ? items[i].source : int(all.size());
    line.width = x;
    line.height = std::max(lh, asc + desc);
    line.top = y;
    line.baseline = y + (line.height - (asc + desc)) / 2 + asc;
    y += line.height;
    out.width = std::max(out.width, line.width);
    out.lines.push_back(std::move(line));
    if (items.empty()) break;
  }

  // A final newline starts one more, empty line (as on iOS and Android; the caret goes there).
  if (!items.empty() && items.back().cp == '\n' && int(out.lines.size()) < maxLines) {
    const Item& ref = items.back();
    TextLine line;
    line.height = std::max(ref.lineHeight, ref.ascent + ref.descent);
    line.top = y;
    line.baseline = y + (line.height - (ref.ascent + ref.descent)) / 2 + ref.ascent;
    line.rtl = ref.base & 1;
    line.sourceStart = line.sourceEnd = int(all.size());
    y += line.height;
    out.lines.push_back(std::move(line));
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
    PlacedGlyph ell{dots.face, dots.glyph, x, ref.pixelSize, ref.fragment, dw};
    ell.level = last.rtl ? 1 : 0;
    last.glyphs.push_back(ell);
    last.width = x + dw;
    out.width = std::max(out.width, last.width);
  }
  for (auto& line : out.lines) reorderLine(line);
  out.height = y;
  out.length = int(all.size());
  return out;
}

} // namespace rnwebos

namespace rnwebos {
LayoutStats g_layoutStats;
TextLayoutResult layoutParagraph(const facebook::react::AttributedString& text,
                                 const facebook::react::ParagraphAttributes& paragraph, float maxWidth, float scale) {
  auto t0 = std::chrono::steady_clock::now();
  auto r = layoutParagraphImpl(text, paragraph, maxWidth, scale);
  g_layoutStats.calls++;
  g_layoutStats.ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return r;
}
} // namespace rnwebos

namespace rnwebos {

namespace {
struct Cluster { int source; float x0, x1; bool rtl; };
// A line's clusters (source, extent), in display order.
std::vector<Cluster> clustersOf(const TextLine& line) {
  std::vector<Cluster> cs;
  for (const auto& g : line.glyphs) {
    if (g.source < 0) continue;
    if (!cs.empty() && cs.back().source == g.source) {
      cs.back().x0 = std::min(cs.back().x0, g.x);
      cs.back().x1 = std::max(cs.back().x1, g.x + g.advance);
    } else {
      cs.push_back({g.source, g.x, g.x + g.advance, (g.level & 1) != 0});
    }
  }
  return cs;
}
int lineOf(const TextLayoutResult& l, int index) {
  for (int i = 0; i < int(l.lines.size()); ++i)
    if (index < l.lines[i].sourceEnd || i + 1 == int(l.lines.size())) return i;
  return 0;
}
} // namespace

CaretPosition caretPosition(const TextLayoutResult& layout, int index) {
  CaretPosition p;
  if (layout.lines.empty()) return p;
  p.line = lineOf(layout, index);
  const TextLine& line = layout.lines[p.line];
  auto cs = clustersOf(line);
  // a cluster starting here: its leading edge
  for (const auto& c : cs)
    if (c.source == index) { p.x = c.rtl ? c.x1 : c.x0; return p; }
  // else after the last cluster before it (its trailing edge), then past trailing spaces
  const Cluster* prev = nullptr;
  for (const auto& c : cs)
    if (c.source < index && (!prev || c.source > prev->source)) prev = &c;
  float x = prev ? (prev->rtl ? prev->x0 : prev->x1) : (line.rtl ? line.width : 0);
  if (line.trailingStart >= 0)
    for (int k = 0; k < int(line.trailing.size()) && line.trailingStart + k < index; ++k)
      x += line.rtl ? -line.trailing[k] : line.trailing[k];
  p.x = x;
  return p;
}

std::vector<int> caretStops(const TextLayoutResult& layout) {
  std::vector<int> stops;
  for (const auto& line : layout.lines) {
    stops.push_back(line.sourceStart);
    for (const auto& c : clustersOf(line)) stops.push_back(c.source);
    for (int k = 0; k <= int(line.trailing.size()); ++k)
      if (line.trailingStart >= 0) stops.push_back(line.trailingStart + k);
    if (line.breakIndex >= 0) stops.push_back(line.breakIndex);
  }
  stops.push_back(layout.length);
  std::sort(stops.begin(), stops.end());
  stops.erase(std::unique(stops.begin(), stops.end()), stops.end());
  return stops;
}

int caretFromX(const TextLayoutResult& layout, int lineIndex, float x) {
  if (layout.lines.empty()) return 0;
  lineIndex = std::clamp(lineIndex, 0, int(layout.lines.size()) - 1);
  const TextLine& line = layout.lines[lineIndex];
  int best = line.sourceStart;
  float bestD = std::numeric_limits<float>::max();
  for (int s : caretStops(layout)) {
    if (s < line.sourceStart || s > line.sourceEnd) continue;
    auto p = caretPosition(layout, s); // (a wrapped line's end is the next line's start)
    if (p.line != lineIndex) continue;
    float d = std::fabs(p.x - x);
    if (d < bestD) { bestD = d; best = s; }
  }
  return best;
}

std::vector<std::pair<float, float>> selectionSpans(const TextLayoutResult& layout, int lineIndex, int start, int end) {
  std::vector<std::pair<float, float>> spans;
  if (lineIndex < 0 || lineIndex >= int(layout.lines.size()) || start >= end) return spans;
  const TextLine& line = layout.lines[lineIndex];
  for (const auto& c : clustersOf(line))
    if (c.source >= start && c.source < end) spans.push_back({c.x0, c.x1});
  if (line.trailingStart >= 0) { // selected trailing spaces, after the glyphs in the line's direction
    float x = caretPosition(layout, line.trailingStart).x;
    for (int k = 0; k < int(line.trailing.size()); ++k) {
      float nx = x + (line.rtl ? -line.trailing[k] : line.trailing[k]);
      if (line.trailingStart + k >= start && line.trailingStart + k < end) spans.push_back({std::min(x, nx), std::max(x, nx)});
      x = nx;
    }
  }
  std::sort(spans.begin(), spans.end());
  std::vector<std::pair<float, float>> merged;
  for (const auto& sp : spans)
    if (!merged.empty() && sp.first <= merged.back().second + 0.5f) merged.back().second = std::max(merged.back().second, sp.second);
    else merged.push_back(sp);
  return merged;
}

} // namespace rnwebos
