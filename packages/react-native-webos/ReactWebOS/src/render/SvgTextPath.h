// react-native-svg's TextPath, which ThorVG doesn't draw: the text laid out by our own text
// layout (the widths ThorVG's text will have, near enough: the same fonts), each character then
// placed on the path as its own <text>, moved to where its middle falls and turned with the path
// there, as SVG lays text on a path (a character past either end is not drawn).
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace rnwebos {

// An SVG path's d, curves and arcs flattened: a polyline per subpath (user units)
std::vector<std::vector<std::pair<float, float>>> flattenSvgPath(const std::string& d);

struct TextOnPath {
  std::string text;        // UTF-8, unescaped
  std::string attrs;       // the <text>'s attributes, for each character (x, y, text-anchor dropped)
  float fontSize = 12;
  std::string fontFamily, fontWeight, fontStyle;
  std::string startOffset; // number or percentage of the path's length
  std::string anchor;      // text-anchor: start, middle, end
};
// The characters as <text> elements on the path (d)
std::string layTextOnPath(const TextOnPath& t, const std::string& d);

} // namespace rnwebos
