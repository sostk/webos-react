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
  int source = -1;          // code point index (over all fragments) of its cluster's first code point; -1: ellipsis
};

struct TextLine {
  std::vector<PlacedGlyph> glyphs;
  float width = 0;     // points
  float top = 0;       // points from paragraph top
  float baseline = 0;  // points from paragraph top
  float height = 0;
  bool rtl = false;    // its paragraph runs right to left: natural alignment is to the right
  // The code points it covers, [sourceStart, sourceEnd): its glyphs' clusters, then trailing spaces
  // (not in glyphs: trailingStart, one advance each), then the space consumed by a wrap or the
  // newline that ends it (breakIndex, else -1).
  int sourceStart = 0, sourceEnd = 0;
  int trailingStart = -1;
  std::vector<float> trailing;
  int breakIndex = -1;
};

struct TextLayoutResult {
  std::vector<TextLine> lines;
  float width = 0, height = 0;
  int length = 0; // code points laid out
};

// Caret and selection geometry over a layout, for text editing. Indices are code point indices
// over the whole attributed string; x is in line coordinates (before alignment), points.
struct CaretPosition { int line = 0; float x = 0; };
// Where the caret goes for `index` (at a wrap, the start of the next line).
CaretPosition caretPosition(const TextLayoutResult& layout, int index);
// The indices the caret may stop at, ascending: cluster boundaries (never inside a grapheme
// cluster), spaces, line ends, the end.
std::vector<int> caretStops(const TextLayoutResult& layout);
// The stop on `line` nearest to x (Up/Down in multiline text).
int caretFromX(const TextLayoutResult& layout, int line, float x);
// Highlight spans of [start, end) on one line: x0, x1 pairs.
std::vector<std::pair<float, float>> selectionSpans(const TextLayoutResult& layout, int line, int start, int end);

struct LayoutStats { long calls = 0; double ms = 0; }; // all threads; approximate
extern LayoutStats g_layoutStats;
TextLayoutResult layoutParagraph(const facebook::react::AttributedString& text,
                                 const facebook::react::ParagraphAttributes& paragraph,
                                 float maxWidth, float scale);

} // namespace rnwebos
