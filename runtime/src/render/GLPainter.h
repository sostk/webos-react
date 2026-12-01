// GLES2 painter: every RN view background/border is one quad shaded by a rounded-rect SDF
// (per-corner radii, per-side border widths, anti-aliased edges). GLES 2.0 only, so it runs on
// every webOS GPU (Mali-400 .. Mali-G52).
#pragma once
#include <GLES2/gl2.h>
#include <array>
#include <unordered_map>
#include <vector>

namespace rnwebos {

using Mat4 = std::array<float, 16>; // column-major, as RN's Transform::matrix

struct RGBA { float r{0}, g{0}, b{0}, a{0}; };

struct BoxStyle {
  float width{0}, height{0};
  RGBA fill;
  RGBA border;
  float radii[4]{0, 0, 0, 0};         // tl, tr, br, bl
  float borderWidths[4]{0, 0, 0, 0};  // left, top, right, bottom
  float opacity{1};
};

class GLPainter {
 public:
  bool init();
  void beginFrame(int width, int height, RGBA clear);
  void drawBox(const Mat4& model, const BoxStyle& style);
  // Axis-aligned clip in framebuffer pixels (top-left origin); pass w<0 to disable.
  void setScissor(int x, int y, int w, int h);

  // Text: glyphs are rasterised on demand into an alpha atlas; drawGlyphs batches one paragraph.
  struct GlyphQuad { int face; uint32_t glyph; float pixelSize; float x, y; RGBA color; }; // x = pen, y = baseline (px)
  void drawGlyphs(const Mat4& model, const std::vector<GlyphQuad>& glyphs, float opacity);

 private:
  GLuint program_{0}, vbo_{0};
  GLint uProj_{-1}, uModel_{-1}, uSize_{-1}, uFill_{-1}, uBorder_{-1}, uRadii_{-1}, uWidths_{-1};
  GLint aPos_{-1};
  Mat4 proj_{};
  void useBoxProgram();

  struct AtlasEntry { float u0, v0, u1, v1; int w, h, left, top; };
  const AtlasEntry* atlasLookup(int face, uint32_t glyph, float px);
  GLuint textProgram_{0}, atlas_{0};
  GLint tProj_{-1}, tModel_{-1}, tAtlas_{-1};
  int atlasX_{0}, atlasY_{0}, atlasRowH_{0};
  static constexpr int kAtlasSize = 1024;
  std::unordered_map<uint64_t, AtlasEntry> atlasMap_;
  std::vector<float> textVerts_;
  bool boxActive_{false};
  int fbHeight_{0};
};

Mat4 mat4Identity();
Mat4 mat4Mul(const Mat4& a, const Mat4& b);
Mat4 mat4Translate(float x, float y);

} // namespace rnwebos
