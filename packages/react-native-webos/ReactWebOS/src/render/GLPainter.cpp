#include "GLPainter.h"
#include "../text/FontManager.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rnwebos {

static const char* kVS = R"(
attribute vec2 aPos;          // unit quad 0..1
uniform mat4 uProj, uModel;
// shared with the fragment shader: precision must match (Mali-4xx has no highp in fragments)
uniform mediump vec2 uSize;
varying mediump vec2 vLocal;  // pixels within the box
void main() {
  vLocal = aPos * uSize;
  gl_Position = uProj * uModel * vec4(vLocal, 0.0, 1.0);
})";

// Signed distance to a rounded box centred at the origin, half-extent b, corner radii r
// (r.x = tr, r.y = br, r.z = tl, r.w = bl in the quadrant convention below).
static const char* kFS = R"(
precision mediump float;
varying vec2 vLocal;
uniform vec2 uSize;
uniform vec4 uFill, uBorder;   // premultiplied
uniform vec4 uRadii;           // tl, tr, br, bl
uniform vec4 uWidths;          // left, top, right, bottom
float sdRound(vec2 p, vec2 b, vec4 r) {
  // pick the corner radius of the quadrant p lies in (y grows downward)
  float rad = p.x < 0.0 ? (p.y < 0.0 ? r.x : r.w) : (p.y < 0.0 ? r.y : r.z);
  vec2 q = abs(p) - b + vec2(rad);
  return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rad;
}
void main() {
  vec2 hs = uSize * 0.5;
  float dOut = sdRound(vLocal - hs, hs, uRadii);
  vec2 innerMin = vec2(uWidths.x, uWidths.y);
  vec2 innerMax = uSize - vec2(uWidths.z, uWidths.w);
  vec2 innerHalf = max((innerMax - innerMin) * 0.5, vec2(0.0));
  vec4 innerR = max(uRadii - vec4(max(uWidths.x, uWidths.y), max(uWidths.z, uWidths.y),
                                  max(uWidths.z, uWidths.w), max(uWidths.x, uWidths.w)), 0.0);
  float dIn = sdRound(vLocal - (innerMin + innerHalf), innerHalf, innerR);
  float aOut = clamp(0.5 - dOut, 0.0, 1.0);
  float aIn = clamp(0.5 - dIn, 0.0, 1.0);
  bool hasBorder = (uWidths.x + uWidths.y + uWidths.z + uWidths.w) > 0.0;
  vec4 c = hasBorder ? mix(uBorder, uFill, aIn) : uFill;
  gl_FragColor = c * aOut;
})";

static const char* kTextVS = R"(
attribute vec2 aPos;
attribute vec2 aUV;
attribute vec4 aColor;
uniform mat4 uProj, uModel;
varying mediump vec2 vUV;
varying lowp vec4 vColor;
void main() {
  vUV = aUV;
  vColor = aColor;
  gl_Position = uProj * uModel * vec4(aPos, 0.0, 1.0);
})";

static const char* kTextFS = R"(
precision mediump float;
varying mediump vec2 vUV;
varying lowp vec4 vColor;
uniform sampler2D uAtlas;
void main() { gl_FragColor = vColor * texture2D(uAtlas, vUV).a; }
)";

static const char* kImageFS = R"(
precision mediump float;
varying vec2 vLocal;
uniform vec2 uSize;
uniform vec4 uRadii;     // tl, tr, br, bl
uniform vec4 uDest;      // x, y, w, h (box-local)
uniform float uOpacity;
uniform sampler2D uTex;
float sdRound(vec2 p, vec2 b, vec4 r) {
  float rad = p.x < 0.0 ? (p.y < 0.0 ? r.x : r.w) : (p.y < 0.0 ? r.y : r.z);
  vec2 q = abs(p) - b + vec2(rad);
  return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rad;
}
void main() {
  vec2 hs = uSize * 0.5;
  float mask = clamp(0.5 - sdRound(vLocal - hs, hs, uRadii), 0.0, 1.0);
  vec2 t = (vLocal - uDest.xy) / uDest.zw;
  float inside = step(0.0, t.x) * step(0.0, t.y) * step(t.x, 1.0) * step(t.y, 1.0);
  gl_FragColor = texture2D(uTex, t) * (mask * inside * uOpacity);
})";

static GLuint compile(GLenum type, const char* src) {
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &src, nullptr);
  glCompileShader(s);
  GLint ok = 0;
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[1024];
    glGetShaderInfoLog(s, sizeof log, nullptr, log);
    std::fprintf(stderr, "[gl] shader compile failed: %s\n", log);
  }
  return s;
}

bool GLPainter::init() {
  program_ = glCreateProgram();
  glAttachShader(program_, compile(GL_VERTEX_SHADER, kVS));
  glAttachShader(program_, compile(GL_FRAGMENT_SHADER, kFS));
  glBindAttribLocation(program_, 0, "aPos");
  glLinkProgram(program_);
  GLint ok = 0;
  glGetProgramiv(program_, GL_LINK_STATUS, &ok);
  if (!ok) {
    char log[1024];
    glGetProgramInfoLog(program_, sizeof log, nullptr, log);
    std::fprintf(stderr, "[gl] program link failed: %s\n", log);
    return false;
  }
  aPos_ = 0;
  uProj_ = glGetUniformLocation(program_, "uProj");
  uModel_ = glGetUniformLocation(program_, "uModel");
  uSize_ = glGetUniformLocation(program_, "uSize");
  uFill_ = glGetUniformLocation(program_, "uFill");
  uBorder_ = glGetUniformLocation(program_, "uBorder");
  uRadii_ = glGetUniformLocation(program_, "uRadii");
  uWidths_ = glGetUniformLocation(program_, "uWidths");
  const float quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
  glGenBuffers(1, &vbo_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);

  textProgram_ = glCreateProgram();
  glAttachShader(textProgram_, compile(GL_VERTEX_SHADER, kTextVS));
  glAttachShader(textProgram_, compile(GL_FRAGMENT_SHADER, kTextFS));
  glBindAttribLocation(textProgram_, 0, "aPos");
  glBindAttribLocation(textProgram_, 1, "aUV");
  glBindAttribLocation(textProgram_, 2, "aColor");
  glLinkProgram(textProgram_);
  glGetProgramiv(textProgram_, GL_LINK_STATUS, &ok);
  if (!ok) { std::fprintf(stderr, "[gl] text program link failed\n"); return false; }
  tProj_ = glGetUniformLocation(textProgram_, "uProj");
  tModel_ = glGetUniformLocation(textProgram_, "uModel");
  tAtlas_ = glGetUniformLocation(textProgram_, "uAtlas");

  imageProgram_ = glCreateProgram();
  glAttachShader(imageProgram_, compile(GL_VERTEX_SHADER, kVS));
  glAttachShader(imageProgram_, compile(GL_FRAGMENT_SHADER, kImageFS));
  glBindAttribLocation(imageProgram_, 0, "aPos");
  glLinkProgram(imageProgram_);
  glGetProgramiv(imageProgram_, GL_LINK_STATUS, &ok);
  if (!ok) { std::fprintf(stderr, "[gl] image program link failed\n"); return false; }
  iProj_ = glGetUniformLocation(imageProgram_, "uProj");
  iModel_ = glGetUniformLocation(imageProgram_, "uModel");
  iSize_ = glGetUniformLocation(imageProgram_, "uSize");
  iRadii_ = glGetUniformLocation(imageProgram_, "uRadii");
  iDest_ = glGetUniformLocation(imageProgram_, "uDest");
  iOpacity_ = glGetUniformLocation(imageProgram_, "uOpacity");
  iTex_ = glGetUniformLocation(imageProgram_, "uTex");

  glGenTextures(1, &atlas_);
  glBindTexture(GL_TEXTURE_2D, atlas_);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, kAtlasSize, kAtlasSize, 0, GL_ALPHA, GL_UNSIGNED_BYTE, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return true;
}

void GLPainter::useBoxProgram() {
  if (boxActive_) return;
  glUseProgram(program_);
  glUniformMatrix4fv(uProj_, 1, GL_FALSE, proj_.data());
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glDisableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  glEnableVertexAttribArray(aPos_);
  glVertexAttribPointer(aPos_, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  boxActive_ = true;
}

const GLPainter::AtlasEntry* GLPainter::atlasLookup(int face, uint32_t glyph, float px) {
  uint64_t key = (uint64_t(uint32_t(face)) << 48) ^ (uint64_t(glyph) << 16) ^ uint64_t(std::lround(px * 4));
  if (auto it = atlasMap_.find(key); it != atlasMap_.end()) return &it->second;
  GlyphBitmap bm;
  if (!FontManager::shared().rasterize(face, glyph, px, bm)) return nullptr;
  AtlasEntry e{0, 0, 0, 0, bm.width, bm.height, bm.left, bm.top};
  if (bm.width > 0 && bm.height > 0) {
    const int pad = 1;
    if (atlasX_ + bm.width + pad > kAtlasSize) { atlasX_ = 0; atlasY_ += atlasRowH_ + pad; atlasRowH_ = 0; }
    if (atlasY_ + bm.height + pad > kAtlasSize) {
      // Full: start over. Glyphs of the current frame are re-rasterised as they are drawn.
      atlasMap_.clear(); atlasX_ = atlasY_ = atlasRowH_ = 0;
      atlasResets_++;
    }
    glBindTexture(GL_TEXTURE_2D, atlas_);
    glTexSubImage2D(GL_TEXTURE_2D, 0, atlasX_, atlasY_, bm.width, bm.height, GL_ALPHA, GL_UNSIGNED_BYTE, bm.pixels.data());
    e.u0 = float(atlasX_) / kAtlasSize;
    e.v0 = float(atlasY_) / kAtlasSize;
    e.u1 = float(atlasX_ + bm.width) / kAtlasSize;
    e.v1 = float(atlasY_ + bm.height) / kAtlasSize;
    atlasX_ += bm.width + pad;
    atlasRowH_ = std::max(atlasRowH_, bm.height);
  }
  return &(atlasMap_[key] = e);
}

void GLPainter::drawGlyphs(const Mat4& model, const std::vector<GlyphQuad>& glyphs, float opacity) {
  textVerts_.clear();
  for (const auto& g : glyphs) {
    const AtlasEntry* e = atlasLookup(g.face, g.glyph, g.pixelSize);
    if (!e || e->w == 0) continue;
    float a = g.color.a * opacity;
    float r = g.color.r * a, gg = g.color.g * a, b = g.color.b * a;
    float x0 = std::round(g.x) + e->left, y0 = std::round(g.y) - e->top;
    float x1 = x0 + e->w, y1 = y0 + e->h;
    const float v[6][8] = {{x0, y0, e->u0, e->v0, r, gg, b, a}, {x1, y0, e->u1, e->v0, r, gg, b, a},
                           {x0, y1, e->u0, e->v1, r, gg, b, a}, {x1, y0, e->u1, e->v0, r, gg, b, a},
                           {x1, y1, e->u1, e->v1, r, gg, b, a}, {x0, y1, e->u0, e->v1, r, gg, b, a}};
    for (auto& row : v) textVerts_.insert(textVerts_.end(), row, row + 8);
  }
  if (textVerts_.empty()) return;
  boxActive_ = false;
  glUseProgram(textProgram_);
  glUniformMatrix4fv(tProj_, 1, GL_FALSE, proj_.data());
  glUniformMatrix4fv(tModel_, 1, GL_FALSE, model.data());
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, atlas_);
  glUniform1i(tAtlas_, 0);
  glBindBuffer(GL_ARRAY_BUFFER, 0); // client-side arrays
  const GLsizei stride = 8 * sizeof(float);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, textVerts_.data());
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, textVerts_.data() + 2);
  glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, stride, textVerts_.data() + 4);
  glDrawArrays(GL_TRIANGLES, 0, GLsizei(textVerts_.size() / 8));
}

void GLPainter::beginFrame(int w, int h, RGBA clear) {
  fbHeight_ = h;
  glViewport(0, 0, w, h);
  glDisable(GL_SCISSOR_TEST);
  glClearColor(clear.r, clear.g, clear.b, clear.a);
  glClear(GL_COLOR_BUFFER_BIT);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // premultiplied alpha
  // pixels (top-left origin) -> clip space
  proj_ = {2.0f / w, 0, 0, 0, 0, -2.0f / h, 0, 0, 0, 0, -1.0f / 4096.0f, 0, -1, 1, 0, 1};
  boxActive_ = false;
  useBoxProgram();
}

void GLPainter::setScissor(int x, int y, int w, int h) {
  if (w < 0) { glDisable(GL_SCISSOR_TEST); return; }
  glEnable(GL_SCISSOR_TEST);
  glScissor(x, fbHeight_ - (y + h), w < 0 ? 0 : w, h < 0 ? 0 : h);
}

void GLPainter::drawBox(const Mat4& model, const BoxStyle& s) {
  const float o = s.opacity;
  auto pm = [o](const RGBA& c) { float a = c.a * o; return RGBA{c.r * a, c.g * a, c.b * a, a}; };
  RGBA f = pm(s.fill), b = pm(s.border);
  if (f.a <= 0.001f && b.a <= 0.001f) return;
  useBoxProgram();
  glUniformMatrix4fv(uModel_, 1, GL_FALSE, model.data());
  glUniform2f(uSize_, s.width, s.height);
  glUniform4f(uFill_, f.r, f.g, f.b, f.a);
  glUniform4f(uBorder_, b.r, b.g, b.b, b.a);
  glUniform4f(uRadii_, s.radii[0], s.radii[1], s.radii[2], s.radii[3]);
  glUniform4f(uWidths_, s.borderWidths[0], s.borderWidths[1], s.borderWidths[2], s.borderWidths[3]);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GLPainter::drawImage(const Mat4& model, float w, float h, const float radii[4], GLuint texture,
                          const float dest[4], float opacity) {
  if (!texture || opacity <= 0.001f || dest[2] <= 0 || dest[3] <= 0) return;
  boxActive_ = false;
  glUseProgram(imageProgram_);
  glUniformMatrix4fv(iProj_, 1, GL_FALSE, proj_.data());
  glUniformMatrix4fv(iModel_, 1, GL_FALSE, model.data());
  glUniform2f(iSize_, w, h);
  glUniform4f(iRadii_, radii[0], radii[1], radii[2], radii[3]);
  glUniform4f(iDest_, dest[0], dest[1], dest[2], dest[3]);
  glUniform1f(iOpacity_, opacity);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, texture);
  glUniform1i(iTex_, 0);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glDisableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GLPainter::punchHole(const Mat4& model, float w, float h, const float radii[4]) {
  useBoxProgram();
  glBlendFunc(GL_ONE, GL_ZERO); // replace, don't blend: alpha 0 reaches the framebuffer
  glUniformMatrix4fv(uModel_, 1, GL_FALSE, model.data());
  glUniform2f(uSize_, w, h);
  glUniform4f(uFill_, 0, 0, 0, 0);
  glUniform4f(uBorder_, 0, 0, 0, 0);
  glUniform4f(uRadii_, radii[0], radii[1], radii[2], radii[3]);
  glUniform4f(uWidths_, 0, 0, 0, 0);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}

Mat4 mat4Identity() { return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}; }

Mat4 mat4Mul(const Mat4& a, const Mat4& b) {
  Mat4 r{};
  for (int c = 0; c < 4; ++c)
    for (int row = 0; row < 4; ++row) {
      float v = 0;
      for (int k = 0; k < 4; ++k) v += a[k * 4 + row] * b[c * 4 + k];
      r[c * 4 + row] = v;
    }
  return r;
}

Mat4 mat4Translate(float x, float y) {
  Mat4 m = mat4Identity();
  m[12] = x;
  m[13] = y;
  return m;
}

} // namespace rnwebos
