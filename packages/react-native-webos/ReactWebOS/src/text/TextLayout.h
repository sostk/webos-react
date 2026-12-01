// Paragraph layout shared by measurement (JS thread, for Yoga) and painting (UI thread), so both
// always agree. Greedy word wrap, explicit newlines, numberOfLines with tail ellipsis.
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
};

struct TextLine {
  std::vector<PlacedGlyph> glyphs;
  float width = 0;     // points
  float top = 0;       // points from paragraph top
  float baseline = 0;  // points from paragraph top
  float height = 0;
};

struct TextLayoutResult {
  std::vector<TextLine> lines;
  float width = 0, height = 0;
};

TextLayoutResult layoutParagraph(const facebook::react::AttributedString& text,
                                 const facebook::react::ParagraphAttributes& paragraph,
                                 float maxWidth, float scale);

} // namespace rnwebos
