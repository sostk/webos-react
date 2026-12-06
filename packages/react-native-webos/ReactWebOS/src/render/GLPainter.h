// GLES2 painter: every RN view background/border is one quad shaded by a rounded-rect SDF
// (per-corner radii, per-side border widths, anti-aliased edges). GLES 2.0 only, so it runs on
// every webOS GPU (Mali-400 .. Mali-G52).
#pragma once
#include <GLES2/gl2.h>
#include <array>
#include <cstdint>
#include <unordered_map>
#include <deque>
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

// A blurred rounded rect (box-shadow / iOS shadow*). Rects are relative to the model's origin, in
// pixels. `box` is the view's own box: an outer CSS shadow is not drawn inside it, an inset one only
// inside it. sigma: the Gaussian's standard deviation (CSS blur radius / 2).
struct ShadowStyle {
  float rect[4]{};        // x, y, w, h of the shadow's shape (offset and spread applied)
  float radii[4]{};       // its corner radii
  float box[4]{};         // the view's box
  float boxRadii[4]{};
  RGBA color;
  float sigma{0};
  enum Mode : int32_t { Plain, Outer, Inset } mode{Outer}; // Plain: not cut by the box (iOS)
  float opacity{1};
};

// A linear or radial gradient filling a rounded box (backgroundImage). Up to kMaxStops stops.
struct GradientStyle {
  static constexpr int kMaxStops = 8;
  int32_t radial{0};
  float geom[4]{};        // linear: direction x, y, 1/length; radial: centre x, y, 1/rx, 1/ry (px)
  int32_t count{0};
  RGBA colors[kMaxStops]; // straight alpha
  float stops[kMaxStops]{}; // 0..1 along the gradient line / ray, ascending
  float tile[4]{0, 0, -1, -1}; // backgroundSize/Position: the gradient's tile in the box (px); w < 0: the box
  float repeat[2]{1, 1};       // backgroundRepeat per axis: 1 tiles, 0 one tile only
};

// Partial redraw: the draw calls of a frame are recorded, each with the screen rect it can touch
// (cut to its clip) and a hash of everything that decides its pixels. endFrame() compares them
// with the previous frame's: the rects of calls added, removed or changed are the damage. Only the
// calls touching the damage are replayed, scissored to it: into the window itself when its buffer
// is preserved across swaps (EGL_BUFFER_PRESERVED; the TV's EGL has neither buffer age nor
// swap-with-damage), else into a retained framebuffer texture that is then copied to the window. With no damage nothing is drawn or
// presented. Draw order changes among otherwise identical calls are not seen (no such case yet).
class GLPainter {
 public:
  bool init();
  void beginFrame(int width, int height, RGBA clear);
  // Draws the frame's damage; false if nothing changed (don't present).
  bool endFrame();
  void setFullRedraw(bool on) { forceFull_ = on; } // debugging: always draw everything
  void setShowDamage(bool on) { showDamage_ = on; } // debugging: outline the damage in red
  // The window keeps its content across swaps: draw the damage straight into it (no retained
  // texture, no copy). Else a retained texture is used.
  void setWindowPreserved(bool on) { windowPreserved_ = on; needFull_ = true; }
  float lastDamage() const { return lastDamage_; }  // fraction of the screen drawn by the last frame
  void drawBox(const Mat4& model, const BoxStyle& style);
  // Writes transparent pixels (no blending) so the TV's video plane shows through.
  void punchHole(const Mat4& model, float width, float height, const float radii[4]);
  // Axis-aligned clip in framebuffer pixels (top-left origin); pass w<0 to disable.
  void setScissor(int x, int y, int w, int h);
  // Rounded clip for what is drawn next (framebuffer pixels: x, y, w, h; radii tl, tr, br, bl),
  // on top of the scissor; null or w < 0: none.
  void setRoundClip(const float rect[4], const float radii[4]);
  // CSS filter's colour functions for what is drawn next: a 4x5 matrix, rows r, g, b, a of
  // (r, g, b, a, constant) on straight colour; null: none.
  void setColorFilter(const float* m20);
  // CSS filter blur(): what is drawn between these is drawn offscreen, blurred (sigma in pixels)
  // and composited, as one call (partial redraw sees any change inside it). Nest freely.
  void pushBlur(float sigma);
  void popBlur();
  // CSS filter drop-shadow() of what is drawn until popBlur(): the shape of its pixels (text,
  // images, boxes), offset (dx, dy pixels), blurred (sigma pixels, may be 0), in `color`, under it
  void pushDropShadow(float sigma, RGBA color, float dx, float dy);

  // Text: glyphs are rasterised on demand into an alpha atlas; drawGlyphs batches one paragraph.
  struct GlyphQuad { int face; uint32_t glyph; float pixelSize; float x, y; RGBA color; }; // x = pen, y = baseline (px)
  void drawGlyphs(const Mat4& model, const std::vector<GlyphQuad>& glyphs, float opacity);
  // glyph atlas use: rows filled (0..1) and times it was full and reset
  float atlasFill() const { return float(atlasY_ + atlasRowH_) / kAtlasSize; }
  int atlasResets() const { return atlasResets_; }

  // Image: a box of `width x height` (with corner radii) showing `texture` placed at `dest`
  // (box-local rect: x, y, w, h; may exceed the box for cover/center, which crops).
  // `version` changes whenever the texture's pixels do (a recycled texture id is otherwise unseen).
  void drawImage(const Mat4& model, float width, float height, const float radii[4], GLuint texture,
                 const float dest[4], float opacity, uint64_t version = 0);
  void drawShadow(const Mat4& model, const ShadowStyle& s);
  void drawGradient(const Mat4& model, float width, float height, const float radii[4], const GradientStyle& g,
                    float opacity);

 private:
  enum class Kind : uint8_t { Box, Hole, Glyphs, Image, Shadow, Gradient, Layer };
  struct Cmd {
    Kind kind;
    Mat4 model;
    BoxStyle box;          // Box; Hole and Image: width, height, radii
    GLuint texture = 0;    // Image
    float dest[4]{};       // Image
    float opacity = 1;     // Glyphs, Image
    uint32_t glyphs = 0;   // Glyphs: index into glyphPool_; Shadow, Gradient: into shadows_, gradients_
    int clip[4]{0, 0, -1, -1}; // scissor when drawn (x, y, w, h; top-left origin), w < 0: none
    float roundClip[8]{0, 0, -1, -1, 0, 0, 0, 0}; // rounded clip: rect, radii (w < 0: none)
    bool hasFilter = false;
    float filter[20]{};    // colour filter when drawn (setColorFilter)
    int bbox[4]{};         // x0, y0, x1, y1: pixels it may touch (inside clip and framebuffer)
    uint64_t hash = 0;
  };
  bool record(Cmd& c, float x0, float y0, float x1, float y1); // local rect -> bbox; false if empty
  // blur layers: their calls (recorded into them while open), sigma, the clip when opened
  // shadow: a drop-shadow() layer: drawn tinted in `tint` (premultiplied), offset by dx, dy and
  // blurred, then its calls drawn as they are. src: the screen pixels its texture holds.
  struct LayerRec {
    std::vector<Cmd> cmds; float sigma{0}; int clip[4]{}; float roundClip[8]{};
    bool shadow{false}; float tint[4]{}; float dx{0}, dy{0}; int src[4]{};
  };
  std::vector<LayerRec> layers_;
  std::vector<size_t> openLayers_; // SIZE_MAX: a blur too small to draw (not a layer)
  std::vector<Cmd>& recording() { return openLayers_.empty() || openLayers_.back() == SIZE_MAX ? cmdsTarget() : layers_[openLayers_.back()].cmds; }
  std::vector<Cmd>& cmdsTarget(); // the innermost real layer's calls, or the frame's
  // where calls are drawn: the window / retained frame, or a layer's texture (screen pixels ->
  // target: (p - origin) / scale), height in target pixels
  struct Target { GLuint fbo{0}; float ox{0}, oy{0}, k{1}; int w{0}, h{0}; };
  Target target_;
  void bindTarget(const Target& t);
  void scissorScreen(int x0, int y0, int x1, int y1);
  void execCmd(const Cmd& c, int x0, int y0, int x1, int y1);
  void drawLayer(const Cmd& c, int depth, int x0, int y0, int x1, int y1);
  struct LayerTex { GLuint tex[2]{}, fbo[2]{}; int w{0}, h{0}; };
  std::deque<LayerTex> layerTex_; // per nesting depth (a deque: a nested layer grows it while an outer one holds its own)
  GLuint blurProgram_{0}, compositeProgram_{0};
  GLint blTex_{-1}, blStep_{-1}, blSigma_{-1}, blScale_{-1};
  GLint coProj_{-1}, coModel_{-1}, coSize_{-1}, coTex_{-1}, coMap_{-1}, coTint_{-1};

  void execBox(const Mat4& model, const BoxStyle& style);
  void execHole(const Mat4& model, float width, float height, const float radii[4]);
  void execGlyphs(const Mat4& model, const std::vector<GlyphQuad>& glyphs, float opacity);
  void execImage(const Mat4& model, float width, float height, const float radii[4], GLuint texture,
                 const float dest[4], float opacity);
  void execShadow(const Mat4& model, const BoxStyle& quad, const ShadowStyle& s);
  void execGradient(const Mat4& model, const BoxStyle& box, const GradientStyle& g, float opacity);
  void bindQuad();
  std::vector<ShadowStyle> shadows_;
  std::vector<GradientStyle> gradients_;
  GLuint shadowProgram_{0}, gradientProgram_{0};
  GLint sProj_{-1}, sModel_{-1}, sSize_{-1}, sRect_{-1}, sRadii_{-1}, sBox_{-1}, sBoxRadii_{-1}, sColor_{-1},
      sSigma_{-1}, sMode_{-1};
  GLint gProj_{-1}, gModel_{-1}, gSize_{-1}, gRadii_{-1}, gGeom_{-1}, gRadial_{-1}, gCount_{-1}, gColors_{-1},
      gStops_{-1}, gOpacity_{-1}, gTile_{-1}, gRepeat_{-1};
  void glScissorTopLeft(int x, int y, int w, int h);
  bool ensureTarget();
  std::vector<Cmd> cmds_, prevCmds_;
  std::vector<std::vector<GlyphQuad>> glyphPool_;
  size_t glyphsUsed_ = 0;
  int clip_[4]{0, 0, -1, -1};
  float roundClip_[8]{0, 0, -1, -1, 0, 0, 0, 0};
  const float* curClip_ = roundClip_; // the drawn command's, while endFrame draws
  bool filterOn_ = false;
  float filter_[20]{};
  const float* curFilter_ = nullptr;  // the drawn command's filter, while endFrame draws
  struct ClipLocations { GLint clip{-1}, radii{-1}, fbH{-1}, filterM{-1}, filterB{-1}, filterOn{-1}; };
  static ClipLocations clipLocations(GLuint program);
  void applyClip(const ClipLocations& l);
  ClipLocations boxClip_, textClip_, imageClip_, shadowClip_, gradientClip_, compositeClip_;
  RGBA clear_{}, prevClear_{-1, -1, -1, -1};
  int fbWidth_{0};
  bool forceFull_{false}, showDamage_{false}, needFull_{true}, windowPreserved_{false};
  float lastDamage_{0};
  GLuint fbo_{0}, fboTex_{0}, blitProgram_{0};
  int fboW_{0}, fboH_{0};
  bool fboFailed_{false};
  GLint bTex_{-1};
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
  int atlasResets_{0};
  static constexpr int kAtlasSize = 1024;
  std::unordered_map<uint64_t, AtlasEntry> atlasMap_;
  std::vector<float> textVerts_;
  bool boxActive_{false};
  GLuint imageProgram_{0};
  GLint iProj_{-1}, iModel_{-1}, iSize_{-1}, iRadii_{-1}, iDest_{-1}, iOpacity_{-1}, iTex_{-1};
  int fbHeight_{0};
};

Mat4 mat4Identity();
Mat4 mat4Mul(const Mat4& a, const Mat4& b);
Mat4 mat4Translate(float x, float y);

} // namespace rnwebos
