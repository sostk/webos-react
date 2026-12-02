// Paragraph layout shared by measurement (JS thread, for Yoga) and painting (UI thread), so both
// always agree. Greedy word wrap, explicit newlines, numberOfLines with tail ellipsis, Unicode bidi
// (UAX #9 via SheenBidi): lines break in logical order and are then reordered for display.
#pragma once
#include <react/renderer/attributedstring/AttributedString.h>
#include <react/renderer/attributedstring/ParagraphAttributes.h>
#include <vector>

namespace rnwebos {

struct PlacedGlyph {
  int face;
  uint32_t glyph;
  float x;          // pen position within the line, points
  float pixelSize;  // font size in pixels (points * scale)
  int fragment;     // index into AttributedString fragments (colour, decoration)
  float advance;    // points
  float dx = 0, dy = 0; // shaping offsets (points; dy up)
  uint8_t level = 0;     // bidi embedding level (odd: right-to-left)
  bool clusterStart = true; // first glyph of its cluster (clusters move as one when reordered)
};

struct TextLine {
  std::vector<PlacedGlyph> glyphs;
  float width = 0;     // points
  float top = 0;       // points from paragraph top
  float baseline = 0;  // points from paragraph top
  float height = 0;
  bool rtl = false;    // its paragraph runs right to left: natural alignment is to the right
};

struct TextLayoutResult {
  std::vector<TextLine> lines;
  float width = 0, height = 0;
};

struct LayoutStats { long calls = 0; double ms = 0; }; // all threads; approximate
extern LayoutStats g_layoutStats;
TextLayoutResult layoutParagraph(const facebook::react::AttributedString& text,
                                 const facebook::react::ParagraphAttributes& paragraph,
                                 float maxWidth, float scale);

} // namespace rnwebos
