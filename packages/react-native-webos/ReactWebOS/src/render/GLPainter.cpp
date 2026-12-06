#include "GLPainter.h"
#include "../text/FontManager.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

namespace rnwebos {

// Rounded clip (overflow: hidden with border radii): every fragment shader multiplies its colour
// by the coverage of the innermost rounded clip at the pixel (anti-aliased, like a box's edge).
static const char* kClipGLSL = R"(
precision mediump float;
uniform vec4 uClip;      // x, y, w, h: framebuffer pixels, top-left origin; w < 0: no rounded clip
uniform vec4 uClipRadii; // tl, tr, br, bl
uniform float uFbH;
// CSS filter (colour functions): out = M * straight colour + B, every draw of the filtered views
uniform mat4 uFilterM;
uniform vec4 uFilterB;
uniform float uFilterOn;
vec4 filt(vec4 c) {
  if (uFilterOn < 0.5) return c;
  vec4 s = vec4(c.a > 0.0 ? c.rgb / c.a : vec3(0.0), c.a);
  s = clamp(uFilterM * s + uFilterB, 0.0, 1.0);
  return vec4(s.rgb * s.a, s.a);
}
float clipMask() {
  if (uClip.z < 0.0) return 1.0;
  vec2 hs = uClip.zw * 0.5;
  vec2 q = vec2(gl_FragCoord.x, uFbH - gl_FragCoord.y) - uClip.xy - hs;
  float rad = q.x < 0.0 ? (q.y < 0.0 ? uClipRadii.x : uClipRadii.w) : (q.y < 0.0 ? uClipRadii.y : uClipRadii.z);
  vec2 d = abs(q) - hs + vec2(rad);
  return clamp(0.5 - (min(max(d.x, d.y), 0.0) + length(max(d, 0.0)) - rad), 0.0, 1.0);
}
)";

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
  gl_FragColor = filt(c) * (aOut * clipMask());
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
void main() { gl_FragColor = filt(vColor) * (texture2D(uAtlas, vUV).a * clipMask()); }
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
  gl_FragColor = filt(texture2D(uTex, t)) * (mask * inside * uOpacity * clipMask());
})";

// Shadow: the shape's signed distance d, covered by a Gaussian's CDF (the logistic approximation
// 1 / (1 + e^(1.702 d / sigma))): exact along straight edges, close enough at the corners.
static const char* kShadowFS = R"(
precision mediump float;
varying vec2 vLocal;
uniform vec2 uSize;
uniform vec4 uRect, uRadii, uBox, uBoxRadii;
uniform vec4 uColor;           // premultiplied, opacity applied
uniform float uSigma;
uniform float uMode;           // 0 plain, 1 outer (not inside the box), 2 inset (only inside it)
float sdRound(vec2 p, vec2 b, vec4 r) {
  float rad = p.x < 0.0 ? (p.y < 0.0 ? r.x : r.w) : (p.y < 0.0 ? r.y : r.z);
  vec2 q = abs(p) - b + vec2(rad);
  return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rad;
}
float cover(vec4 rect, vec4 radii, float sigma) {
  vec2 hs = rect.zw * 0.5;
  float d = sdRound(vLocal - rect.xy - hs, hs, radii);
  if (sigma < 0.5) return clamp(0.5 - d, 0.0, 1.0);
  return 1.0 / (1.0 + exp(clamp(1.702 * d / sigma, -15.0, 15.0)));
}
void main() {
  float a = cover(uRect, uRadii, uSigma);
  if (uMode > 1.5) a = (1.0 - a) * cover(uBox, uBoxRadii, 0.0);
  else if (uMode > 0.5) a *= 1.0 - cover(uBox, uBoxRadii, 0.0);
  gl_FragColor = filt(uColor) * (a * clipMask());
})";

// Gradient: t along the line (linear) or the ray (radial), the colour between the stops around it,
// interpolated premultiplied (as CSS), cut to the rounded box.
static const char* kGradientFS = R"(
precision mediump float;
varying vec2 vLocal;
uniform vec2 uSize;
uniform vec4 uRadii;
uniform vec4 uGeom;
uniform float uRadial, uCount, uOpacity;
uniform vec4 uColors[8];       // premultiplied
uniform float uStops[8];
uniform vec4 uTile;            // x, y, w, h in the box; w <= 0: the box itself
uniform vec2 uRepeat;          // per axis: 1 repeated, 0 one tile
float sdRound(vec2 p, vec2 b, vec4 r) {
  float rad = p.x < 0.0 ? (p.y < 0.0 ? r.x : r.w) : (p.y < 0.0 ? r.y : r.z);
  vec2 q = abs(p) - b + vec2(rad);
  return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rad;
}
void main() {
  vec2 hs = uSize * 0.5;
  float mask = clamp(0.5 - sdRound(vLocal - hs, hs, uRadii), 0.0, 1.0);
  vec2 p = vLocal, ts = uSize;
  if (uTile.z > 0.0) {
    ts = uTile.zw;
    p = vLocal - uTile.xy;
    if (uRepeat.x > 0.5) p.x = mod(p.x, ts.x); else mask *= step(0.0, p.x) * step(p.x, ts.x);
    if (uRepeat.y > 0.5) p.y = mod(p.y, ts.y); else mask *= step(0.0, p.y) * step(p.y, ts.y);
  }
  float t = uRadial > 0.5 ? length((p - uGeom.xy) * uGeom.zw) : dot(p - ts * 0.5, uGeom.xy) * uGeom.z + 0.5;
  vec4 c = uColors[0];
  for (int i = 1; i < 8; ++i) {
    if (float(i) >= uCount) break;
    float p0 = uStops[i - 1], p1 = uStops[i];
    if (t >= p0) c = p1 > p0 ? mix(uColors[i - 1], uColors[i], clamp((t - p0) / (p1 - p0), 0.0, 1.0)) : uColors[i];
  }
  gl_FragColor = filt(c) * (mask * uOpacity * clipMask());
})";

// blur(): one pass of a separable Gaussian over a layer's texture (uStep: one texel along the
// pass's axis), 25 taps: sigma up to 4 texels (larger blurs are drawn at a lower resolution).
static const char* kBlurVS = R"(
attribute vec2 aPos;
uniform vec2 uScale;           // the layer's part of the texture
varying vec2 vUV;
void main() { vUV = aPos * uScale; gl_Position = vec4(aPos * 2.0 - 1.0, 0.0, 1.0); }
)";
static const char* kBlurFS = R"(
precision mediump float;
varying vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uStep;
uniform float uSigma;
void main() {
  vec4 sum = vec4(0.0);
  float total = 0.0;
  for (int i = -12; i <= 12; ++i) {
    float x = float(i);
    float w = exp(-x * x / (2.0 * uSigma * uSigma));
    sum += texture2D(uTex, vUV + uStep * x) * w;
    total += w;
  }
  gl_FragColor = sum / total;
})";
// a blurred layer back onto its target: box pixels -> the layer's texels (drawn upside down)
static const char* kCompositeFS = R"(
precision mediump float;
varying vec2 vLocal;
uniform sampler2D uTex;
uniform vec4 uMap;             // scale (screen px per texel), texture w, h, layer height in texels
uniform vec4 uTint;            // a drop shadow: its colour (premultiplied) times the layer's alpha
void main() {
  vec2 uv = vec2(vLocal.x / uMap.x / uMap.y, (uMap.w - vLocal.y / uMap.x) / uMap.z);
  vec4 c = texture2D(uTex, uv);
  if (uTint.a > 0.0) c = uTint * c.a;
  gl_FragColor = c * clipMask();
})";

static const char* kBlitVS = R"(
attribute vec2 aPos;
varying vec2 vUV;
void main() { vUV = aPos; gl_Position = vec4(aPos * 2.0 - 1.0, 0.0, 1.0); }
)";
static const char* kBlitFS = R"(
precision mediump float;
varying vec2 vUV;
uniform sampler2D uTex;
void main() { gl_FragColor = texture2D(uTex, vUV); }
)";

static GLuint compile(GLenum type, const char* src) {
  GLuint s = glCreateShader(type);
  // fragment shaders that use clipMask() get its definition first
  std::string full = type == GL_FRAGMENT_SHADER && std::strstr(src, "clipMask()") ? std::string(kClipGLSL) + src : src;
  const char* text = full.c_str();
  glShaderSource(s, 1, &text, nullptr);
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
  boxClip_ = clipLocations(program_);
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
  textClip_ = clipLocations(textProgram_);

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
  imageClip_ = clipLocations(imageProgram_);

  auto link = [](const char* fs, const char* name) -> GLuint {
    GLuint p = glCreateProgram();
    glAttachShader(p, compile(GL_VERTEX_SHADER, kVS));
    glAttachShader(p, compile(GL_FRAGMENT_SHADER, fs));
    glBindAttribLocation(p, 0, "aPos");
    glLinkProgram(p);
    GLint linked = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &linked);
    if (!linked) { std::fprintf(stderr, "[gl] %s program link failed\n", name); return 0; }
    return p;
  };
  if ((shadowProgram_ = link(kShadowFS, "shadow"))) { // without it shadows are skipped
    sProj_ = glGetUniformLocation(shadowProgram_, "uProj");
    sModel_ = glGetUniformLocation(shadowProgram_, "uModel");
    sSize_ = glGetUniformLocation(shadowProgram_, "uSize");
    sRect_ = glGetUniformLocation(shadowProgram_, "uRect");
    sRadii_ = glGetUniformLocation(shadowProgram_, "uRadii");
    sBox_ = glGetUniformLocation(shadowProgram_, "uBox");
    sBoxRadii_ = glGetUniformLocation(shadowProgram_, "uBoxRadii");
    sColor_ = glGetUniformLocation(shadowProgram_, "uColor");
    sSigma_ = glGetUniformLocation(shadowProgram_, "uSigma");
    sMode_ = glGetUniformLocation(shadowProgram_, "uMode");
    shadowClip_ = clipLocations(shadowProgram_);
  }
  if ((gradientProgram_ = link(kGradientFS, "gradient"))) {
    gProj_ = glGetUniformLocation(gradientProgram_, "uProj");
    gModel_ = glGetUniformLocation(gradientProgram_, "uModel");
    gSize_ = glGetUniformLocation(gradientProgram_, "uSize");
    gRadii_ = glGetUniformLocation(gradientProgram_, "uRadii");
    gGeom_ = glGetUniformLocation(gradientProgram_, "uGeom");
    gRadial_ = glGetUniformLocation(gradientProgram_, "uRadial");
    gCount_ = glGetUniformLocation(gradientProgram_, "uCount");
    gColors_ = glGetUniformLocation(gradientProgram_, "uColors");
    gStops_ = glGetUniformLocation(gradientProgram_, "uStops");
    gOpacity_ = glGetUniformLocation(gradientProgram_, "uOpacity");
    gTile_ = glGetUniformLocation(gradientProgram_, "uTile");
    gRepeat_ = glGetUniformLocation(gradientProgram_, "uRepeat");
    gradientClip_ = clipLocations(gradientProgram_);
  }

  {
    GLuint p = glCreateProgram();
    glAttachShader(p, compile(GL_VERTEX_SHADER, kBlurVS));
    glAttachShader(p, compile(GL_FRAGMENT_SHADER, kBlurFS));
    glBindAttribLocation(p, 0, "aPos");
    glLinkProgram(p);
    GLint linked = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &linked);
    if (linked) {
      blurProgram_ = p;
      blTex_ = glGetUniformLocation(p, "uTex");
      blStep_ = glGetUniformLocation(p, "uStep");
      blSigma_ = glGetUniformLocation(p, "uSigma");
      blScale_ = glGetUniformLocation(p, "uScale");
    } else {
      std::fprintf(stderr, "[gl] blur program link failed\n");
    }
  }
  if ((compositeProgram_ = link(kCompositeFS, "composite"))) {
    coProj_ = glGetUniformLocation(compositeProgram_, "uProj");
    coModel_ = glGetUniformLocation(compositeProgram_, "uModel");
    coSize_ = glGetUniformLocation(compositeProgram_, "uSize");
    coTex_ = glGetUniformLocation(compositeProgram_, "uTex");
    coMap_ = glGetUniformLocation(compositeProgram_, "uMap");
    coTint_ = glGetUniformLocation(compositeProgram_, "uTint");
    compositeClip_ = clipLocations(compositeProgram_);
  }

  blitProgram_ = glCreateProgram();
  glAttachShader(blitProgram_, compile(GL_VERTEX_SHADER, kBlitVS));
  glAttachShader(blitProgram_, compile(GL_FRAGMENT_SHADER, kBlitFS));
  glBindAttribLocation(blitProgram_, 0, "aPos");
  glLinkProgram(blitProgram_);
  glGetProgramiv(blitProgram_, GL_LINK_STATUS, &ok);
  if (!ok) { std::fprintf(stderr, "[gl] blit program link failed\n"); blitProgram_ = 0; }
  bTex_ = blitProgram_ ? glGetUniformLocation(blitProgram_, "uTex") : -1;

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

GLPainter::ClipLocations GLPainter::clipLocations(GLuint program) {
  return {glGetUniformLocation(program, "uClip"), glGetUniformLocation(program, "uClipRadii"),
          glGetUniformLocation(program, "uFbH"), glGetUniformLocation(program, "uFilterM"),
          glGetUniformLocation(program, "uFilterB"), glGetUniformLocation(program, "uFilterOn")};
}

void GLPainter::applyClip(const ClipLocations& l) {
  if (l.clip < 0) return;
  if (target_.fbo == 0 && target_.k == 1 && target_.ox == 0 && target_.oy == 0) {
    glUniform4fv(l.clip, 1, curClip_);
    glUniform4fv(l.radii, 1, curClip_ + 4);
    glUniform1f(l.fbH, float(fbHeight_));
  } else { // in a layer's texture: its origin and scale
    const float k = target_.k;
    float r[4] = {(curClip_[0] - target_.ox) / k, (curClip_[1] - target_.oy) / k, curClip_[2] < 0 ? -1 : curClip_[2] / k,
                  curClip_[3] / k};
    float rr[4] = {curClip_[4] / k, curClip_[5] / k, curClip_[6] / k, curClip_[7] / k};
    glUniform4fv(l.clip, 1, r);
    glUniform4fv(l.radii, 1, rr);
    glUniform1f(l.fbH, float(target_.h));
  }
  if (l.filterOn >= 0) {
    const float* f = curFilter_;
    glUniform1f(l.filterOn, f ? 1.0f : 0.0f);
    if (f) {
      // rows of 5 (r, g, b, a, constant) -> a column-major mat4 and the constants
      float m[16];
      for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) m[c * 4 + r] = f[r * 5 + c];
      const float b[4] = {f[4], f[9], f[14], f[19]};
      glUniformMatrix4fv(l.filterM, 1, GL_FALSE, m);
      glUniform4fv(l.filterB, 1, b);
    }
  }
}

void GLPainter::setColorFilter(const float* m) {
  filterOn_ = m != nullptr;
  if (m) std::copy(m, m + 20, filter_);
}

void GLPainter::setRoundClip(const float rect[4], const float radii[4]) {
  if (!rect || rect[2] < 0) { roundClip_[2] = -1; return; }
  std::copy(rect, rect + 4, roundClip_);
  std::copy(radii, radii + 4, roundClip_ + 4);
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

void GLPainter::execGlyphs(const Mat4& model, const std::vector<GlyphQuad>& glyphs, float opacity) {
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
  applyClip(textClip_);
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

void GLPainter::glScissorTopLeft(int x, int y, int w, int h) {
  glScissor(x, fbHeight_ - (y + h), std::max(0, w), std::max(0, h));
}

void GLPainter::execBox(const Mat4& model, const BoxStyle& s) {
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
  applyClip(boxClip_);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GLPainter::execImage(const Mat4& model, float w, float h, const float radii[4], GLuint texture,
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
  applyClip(imageClip_);
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glDisableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GLPainter::bindQuad() {
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glDisableVertexAttribArray(1);
  glDisableVertexAttribArray(2);
  glEnableVertexAttribArray(0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
}

void GLPainter::execShadow(const Mat4& model, const BoxStyle& quad, const ShadowStyle& s) {
  boxActive_ = false;
  glUseProgram(shadowProgram_);
  glUniformMatrix4fv(sProj_, 1, GL_FALSE, proj_.data());
  glUniformMatrix4fv(sModel_, 1, GL_FALSE, model.data());
  glUniform2f(sSize_, quad.width, quad.height);
  glUniform4fv(sRect_, 1, s.rect);
  glUniform4fv(sRadii_, 1, s.radii);
  glUniform4fv(sBox_, 1, s.box);
  glUniform4fv(sBoxRadii_, 1, s.boxRadii);
  float a = s.color.a * s.opacity;
  glUniform4f(sColor_, s.color.r * a, s.color.g * a, s.color.b * a, a);
  glUniform1f(sSigma_, s.sigma);
  glUniform1f(sMode_, float(s.mode));
  applyClip(shadowClip_);
  bindQuad();
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GLPainter::execGradient(const Mat4& model, const BoxStyle& box, const GradientStyle& g, float opacity) {
  boxActive_ = false;
  glUseProgram(gradientProgram_);
  glUniformMatrix4fv(gProj_, 1, GL_FALSE, proj_.data());
  glUniformMatrix4fv(gModel_, 1, GL_FALSE, model.data());
  glUniform2f(gSize_, box.width, box.height);
  glUniform4fv(gRadii_, 1, box.radii);
  glUniform4fv(gGeom_, 1, g.geom);
  glUniform1f(gRadial_, float(g.radial));
  glUniform1f(gCount_, float(g.count));
  float colors[GradientStyle::kMaxStops * 4];
  for (int i = 0; i < GradientStyle::kMaxStops; ++i) {
    const RGBA& c = g.colors[i];
    colors[i * 4] = c.r * c.a; colors[i * 4 + 1] = c.g * c.a; colors[i * 4 + 2] = c.b * c.a; colors[i * 4 + 3] = c.a;
  }
  glUniform4fv(gColors_, GradientStyle::kMaxStops, colors);
  glUniform1fv(gStops_, GradientStyle::kMaxStops, g.stops);
  glUniform1f(gOpacity_, opacity);
  glUniform4fv(gTile_, 1, g.tile);
  glUniform2fv(gRepeat_, 1, g.repeat);
  applyClip(gradientClip_);
  bindQuad();
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void GLPainter::execHole(const Mat4& model, float w, float h, const float radii[4]) {
  useBoxProgram();
  glBlendFunc(GL_ONE, GL_ZERO); // replace, don't blend: alpha 0 reaches the framebuffer
  glUniformMatrix4fv(uModel_, 1, GL_FALSE, model.data());
  glUniform2f(uSize_, w, h);
  glUniform4f(uFill_, 0, 0, 0, 0);
  glUniform4f(uBorder_, 0, 0, 0, 0);
  glUniform4f(uRadii_, radii[0], radii[1], radii[2], radii[3]);
  glUniform4f(uWidths_, 0, 0, 0, 0);
  applyClip(boxClip_);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
}


// ---- recording ----

static uint64_t mix(uint64_t h, const void* p, size_t n) { // FNV-1a
  auto* b = static_cast<const unsigned char*>(p);
  for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
  return h;
}
template <class T> static uint64_t mixv(uint64_t h, const T& v) { return mix(h, &v, sizeof v); }

void GLPainter::beginFrame(int w, int h, RGBA clear) {
  if (w != fbWidth_ || h != fbHeight_) needFull_ = true;
  fbWidth_ = w;
  fbHeight_ = h;
  clear_ = clear;
  cmds_.clear();
  glyphsUsed_ = 0;
  // (the previous frame's calls may still point into these, but are only compared, not drawn)
  shadows_.clear();
  gradients_.clear();
  clip_[0] = clip_[1] = 0;
  clip_[2] = clip_[3] = -1;
  roundClip_[2] = -1;
  filterOn_ = false;
  layers_.clear();
  openLayers_.clear();
}

std::vector<GLPainter::Cmd>& GLPainter::cmdsTarget() {
  for (auto it = openLayers_.rbegin(); it != openLayers_.rend(); ++it)
    if (*it != SIZE_MAX) return layers_[*it].cmds;
  return cmds_;
}

void GLPainter::pushBlur(float sigma) {
  if (sigma < 0.5f || !blurProgram_ || !compositeProgram_) { openLayers_.push_back(SIZE_MAX); return; }
  LayerRec l;
  l.sigma = sigma;
  std::copy(clip_, clip_ + 4, l.clip);
  std::copy(roundClip_, roundClip_ + 8, l.roundClip);
  layers_.push_back(std::move(l));
  openLayers_.push_back(layers_.size() - 1);
}

void GLPainter::pushDropShadow(float sigma, RGBA color, float dx, float dy) {
  if (!blurProgram_ || !compositeProgram_ || color.a <= 0) { openLayers_.push_back(SIZE_MAX); return; }
  LayerRec l;
  l.sigma = std::max(0.0f, sigma);
  l.shadow = true;
  l.tint[0] = color.r * color.a; l.tint[1] = color.g * color.a; l.tint[2] = color.b * color.a; l.tint[3] = color.a;
  l.dx = dx;
  l.dy = dy;
  std::copy(clip_, clip_ + 4, l.clip);
  std::copy(roundClip_, roundClip_ + 8, l.roundClip);
  layers_.push_back(std::move(l));
  openLayers_.push_back(layers_.size() - 1);
}

void GLPainter::popBlur() {
  if (openLayers_.empty()) return;
  size_t idx = openLayers_.back();
  openLayers_.pop_back();
  if (idx == SIZE_MAX || layers_[idx].cmds.empty()) return;
  LayerRec& l = layers_[idx];
  int b[4] = {1 << 30, 1 << 30, -(1 << 30), -(1 << 30)};
  uint64_t h = mixv(1469598103934665603ull, Kind::Layer);
  h = mixv(h, l.sigma);
  if (l.shadow) { h = mix(h, l.tint, sizeof l.tint); h = mixv(h, l.dx); h = mixv(h, l.dy); }
  for (const auto& c : l.cmds) {
    b[0] = std::min(b[0], c.bbox[0]); b[1] = std::min(b[1], c.bbox[1]);
    b[2] = std::max(b[2], c.bbox[2]); b[3] = std::max(b[3], c.bbox[3]);
    h = mixv(h, c.hash);
  }
  // the blur spreads 3 sigma outward (a shadow's from where it is offset to), within the clip the
  // layer was opened in and the screen
  const int e = int(std::ceil(l.sigma * 3)) + 1;
  int src[4] = {b[0] - e, b[1] - e, b[2] + e, b[3] + e};
  std::copy(src, src + 4, l.src);
  if (l.shadow) {
    const int ox = int(std::floor(l.dx)), oy = int(std::floor(l.dy));
    b[0] = std::min(b[0], src[0] + ox); b[1] = std::min(b[1], src[1] + oy);
    b[2] = std::max(b[2], src[2] + ox + 1); b[3] = std::max(b[3], src[3] + oy + 1);
  } else {
    std::copy(src, src + 4, b);
  }
  int cx0 = 0, cy0 = 0, cx1 = fbWidth_, cy1 = fbHeight_;
  if (l.clip[2] >= 0) {
    cx0 = std::max(cx0, l.clip[0]); cy0 = std::max(cy0, l.clip[1]);
    cx1 = std::min(cx1, l.clip[0] + l.clip[2]); cy1 = std::min(cy1, l.clip[1] + l.clip[3]);
  }
  b[0] = std::max(b[0], cx0); b[1] = std::max(b[1], cy0); b[2] = std::min(b[2], cx1); b[3] = std::min(b[3], cy1);
  if (b[0] >= b[2] || b[1] >= b[3]) return;
  if (!l.shadow) std::copy(b, b + 4, l.src); // (a blur layer holds just what it shows)
  Cmd c{Kind::Layer, mat4Identity(), {}};
  c.glyphs = uint32_t(idx);
  std::copy(b, b + 4, c.bbox);
  std::copy(l.clip, l.clip + 4, c.clip);
  std::copy(l.roundClip, l.roundClip + 8, c.roundClip);
  if (c.roundClip[2] >= 0) h = mix(h, c.roundClip, sizeof c.roundClip);
  c.hash = mix(h, c.bbox, sizeof c.bbox);
  recording().push_back(c);
}

void GLPainter::bindTarget(const Target& t) {
  target_ = t;
  glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
  glViewport(0, 0, t.w, t.h);
  // screen pixels (top-left origin) -> clip space of this target
  const float W = t.w * t.k, H = t.h * t.k;
  proj_ = {2.0f / W, 0, 0, 0, 0, -2.0f / H, 0, 0, 0, 0, -1.0f / 4096.0f, 0,
           -1 - 2 * t.ox / W, 1 + 2 * t.oy / H, 0, 1};
  boxActive_ = false;
}

void GLPainter::scissorScreen(int x0, int y0, int x1, int y1) {
  const Target& t = target_;
  int tx0 = int(std::floor((x0 - t.ox) / t.k)), ty0 = int(std::floor((y0 - t.oy) / t.k));
  int tx1 = int(std::ceil((x1 - t.ox) / t.k)), ty1 = int(std::ceil((y1 - t.oy) / t.k));
  glScissor(tx0, t.h - ty1, std::max(0, tx1 - tx0), std::max(0, ty1 - ty0));
}

void GLPainter::execCmd(const Cmd& c, int x0, int y0, int x1, int y1) {
  scissorScreen(x0, y0, x1, y1); // = clip ∩ damage (bbox is inside the clip)
  curClip_ = c.roundClip;
  curFilter_ = c.hasFilter ? c.filter : nullptr;
  switch (c.kind) {
    case Kind::Box: execBox(c.model, c.box); break;
    case Kind::Hole: execHole(c.model, c.box.width, c.box.height, c.box.radii); break;
    case Kind::Glyphs: execGlyphs(c.model, glyphPool_[c.glyphs], c.opacity); break;
    case Kind::Image: execImage(c.model, c.box.width, c.box.height, c.box.radii, c.texture, c.dest, c.opacity); break;
    case Kind::Shadow: execShadow(c.model, c.box, shadows_[c.glyphs]); break;
    case Kind::Gradient: execGradient(c.model, c.box, gradients_[c.glyphs], c.opacity); break;
    case Kind::Layer: {
      static int depth = 0;
      ++depth;
      drawLayer(c, depth - 1, x0, y0, x1, y1);
      --depth;
      break;
    }
  }
}

// A blur layer: its calls drawn into a texture (at 1/k resolution, k so that sigma <= 4 texels),
// blurred horizontally then vertically, and composited into the current target within the
// region (x0..y1, screen pixels).
void GLPainter::drawLayer(const Cmd& c, int depth, int x0, int y0, int x1, int y1) {
  const LayerRec& l = layers_[c.glyphs];
  const float k = std::clamp(std::ceil(l.sigma / 4.0f), 1.0f, 8.0f);
  const int* src = l.src;
  const int lw = src[2] - src[0], lh = src[3] - src[1];
  const int tw = std::max(1, int(std::ceil(lw / k))), th = std::max(1, int(std::ceil(lh / k)));
  if (int(layerTex_.size()) <= depth) layerTex_.resize(depth + 1);
  LayerTex& lt = layerTex_[depth];
  if (lt.w < tw || lt.h < th) { // grow (both textures), never shrink
    const int nw = std::max(lt.w, tw), nh = std::max(lt.h, th);
    for (int i = 0; i < 2; ++i) {
      if (!lt.tex[i]) { glGenTextures(1, &lt.tex[i]); glGenFramebuffers(1, &lt.fbo[i]); }
      glBindTexture(GL_TEXTURE_2D, lt.tex[i]);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, nw, nh, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      glBindFramebuffer(GL_FRAMEBUFFER, lt.fbo[i]);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lt.tex[i], 0);
    }
    lt.w = nw;
    lt.h = nh;
    glBindFramebuffer(GL_FRAMEBUFFER, target_.fbo);
  }
  const Target outer = target_;
  const float* outerClip = curClip_;
  const float* outerFilter = curFilter_;
  // 1. the calls, into texture 0 (cleared whole: the blur reads past the layer's edge)
  auto clearWhole = [&](int i) {
    glBindFramebuffer(GL_FRAMEBUFFER, lt.fbo[i]);
    glScissor(0, 0, lt.w, lt.h);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
  };
  clearWhole(1);
  clearWhole(0);
  bindTarget({lt.fbo[0], float(src[0]), float(src[1]), k, tw, th});
  for (const Cmd& ch : l.cmds) execCmd(ch, ch.bbox[0], ch.bbox[1], ch.bbox[2], ch.bbox[3]);
  // 2. blur: 0 -> 1 horizontally, 1 -> 0 vertically, over the layer's part
  glDisable(GL_BLEND);
  glUseProgram(blurProgram_);
  glUniform1i(blTex_, 0);
  glUniform1f(blSigma_, std::max(0.5f, l.sigma / k));
  glUniform2f(blScale_, float(tw) / lt.w, float(th) / lt.h);
  bindQuad();
  glActiveTexture(GL_TEXTURE0);
  for (int pass = 0; pass < 2; ++pass) {
    glBindFramebuffer(GL_FRAMEBUFFER, lt.fbo[1 - pass]);
    glViewport(0, 0, tw, th);
    glScissor(0, 0, tw, th);
    glBindTexture(GL_TEXTURE_2D, lt.tex[pass]);
    glUniform2f(blStep_, pass == 0 ? 1.0f / lt.w : 0.0f, pass == 0 ? 0.0f : 1.0f / lt.h);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  }
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  // 3. back onto the target it belongs to
  bindTarget(outer);
  curClip_ = outerClip;
  curFilter_ = nullptr;
  scissorScreen(x0, y0, x1, y1);
  glUseProgram(compositeProgram_);
  Mat4 model = mat4Translate(float(src[0]) + (l.shadow ? l.dx : 0), float(src[1]) + (l.shadow ? l.dy : 0));
  glUniform4f(coTint_, l.tint[0], l.tint[1], l.tint[2], l.shadow ? l.tint[3] : 0.0f);
  glUniformMatrix4fv(coProj_, 1, GL_FALSE, proj_.data());
  glUniformMatrix4fv(coModel_, 1, GL_FALSE, model.data());
  glUniform2f(coSize_, float(lw), float(lh));
  glUniform4f(coMap_, k, float(lt.w), float(lt.h), float(th));
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, lt.tex[0]);
  glUniform1i(coTex_, 0);
  applyClip(compositeClip_);
  bindQuad();
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  boxActive_ = false;
  curFilter_ = outerFilter;
  if (l.shadow) // the content, over its shadow, as it would have been drawn
    for (const Cmd& ch : l.cmds) {
      int r[4] = {std::max(x0, ch.bbox[0]), std::max(y0, ch.bbox[1]), std::min(x1, ch.bbox[2]), std::min(y1, ch.bbox[3])};
      if (r[0] < r[2] && r[1] < r[3]) execCmd(ch, r[0], r[1], r[2], r[3]);
    }
}

void GLPainter::setScissor(int x, int y, int w, int h) {
  clip_[0] = x; clip_[1] = y; clip_[2] = w; clip_[3] = h;
}

// The local rect [x0,x1] x [y0,y1] under c.model, in framebuffer pixels (+1 for anti-aliasing),
// cut to the clip and the framebuffer; the hash gets everything else in c.
bool GLPainter::record(Cmd& c, float x0, float y0, float x1, float y1) {
  const Mat4& m = c.model;
  float xs[4] = {x0, x1, x0, x1}, ys[4] = {y0, y0, y1, y1};
  float bx0 = 1e9f, by0 = 1e9f, bx1 = -1e9f, by1 = -1e9f;
  for (int i = 0; i < 4; ++i) {
    float w = m[3] * xs[i] + m[7] * ys[i] + m[15];
    if (w <= 0) w = 1;
    float x = (m[0] * xs[i] + m[4] * ys[i] + m[12]) / w, y = (m[1] * xs[i] + m[5] * ys[i] + m[13]) / w;
    bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); by0 = std::min(by0, y); by1 = std::max(by1, y);
  }
  int b[4] = {int(std::floor(bx0)) - 1, int(std::floor(by0)) - 1, int(std::ceil(bx1)) + 1, int(std::ceil(by1)) + 1};
  int cx0 = 0, cy0 = 0, cx1 = fbWidth_, cy1 = fbHeight_;
  std::copy(clip_, clip_ + 4, c.clip);
  std::copy(roundClip_, roundClip_ + 8, c.roundClip);
  c.hasFilter = filterOn_;
  if (filterOn_) std::copy(filter_, filter_ + 20, c.filter);
  if (clip_[2] >= 0) {
    cx0 = std::max(cx0, clip_[0]); cy0 = std::max(cy0, clip_[1]);
    cx1 = std::min(cx1, clip_[0] + clip_[2]); cy1 = std::min(cy1, clip_[1] + clip_[3]);
  }
  b[0] = std::max(b[0], cx0); b[1] = std::max(b[1], cy0); b[2] = std::min(b[2], cx1); b[3] = std::min(b[3], cy1);
  if (b[0] >= b[2] || b[1] >= b[3]) return false;
  std::copy(b, b + 4, c.bbox);
  uint64_t h = 1469598103934665603ull;
  h = mixv(h, c.kind);
  h = mix(h, c.model.data(), sizeof(float) * 16);
  h = mix(h, &c.box, sizeof c.box);
  h = mixv(h, c.texture);
  h = mix(h, c.dest, sizeof c.dest);
  h = mixv(h, c.opacity);
  h = mix(h, c.bbox, sizeof c.bbox);
  if (c.roundClip[2] >= 0) h = mix(h, c.roundClip, sizeof c.roundClip);
  if (c.hasFilter) h = mix(h, c.filter, sizeof c.filter);
  c.hash = mixv(h, c.hash); // the caller's extra content hash (glyphs, image version)
  recording().push_back(c);
  return true;
}

void GLPainter::drawBox(const Mat4& model, const BoxStyle& s) {
  if ((s.fill.a <= 0.001f && s.border.a <= 0.001f) || s.opacity <= 0.001f) return;
  Cmd c{Kind::Box, model, s};
  record(c, 0, 0, s.width, s.height);
}

void GLPainter::punchHole(const Mat4& model, float w, float h, const float radii[4]) {
  Cmd c{Kind::Hole, model, {}};
  c.box.width = w;
  c.box.height = h;
  std::copy(radii, radii + 4, c.box.radii);
  record(c, 0, 0, w, h);
}

void GLPainter::drawImage(const Mat4& model, float w, float h, const float radii[4], GLuint texture,
                          const float dest[4], float opacity, uint64_t version) {
  if (!texture || opacity <= 0.001f || dest[2] <= 0 || dest[3] <= 0) return;
  Cmd c{Kind::Image, model, {}};
  c.box.width = w;
  c.box.height = h;
  std::copy(radii, radii + 4, c.box.radii);
  c.texture = texture;
  std::copy(dest, dest + 4, c.dest);
  c.opacity = opacity;
  c.hash = version;
  record(c, 0, 0, w, h); // the image is cut to the box
}

void GLPainter::drawShadow(const Mat4& model, const ShadowStyle& s) {
  if (!shadowProgram_ || s.color.a * s.opacity <= 0.001f) return;
  // the quad: the shape grown by 3 sigma (the blur's reach); an inset shadow stays in the box
  float x, y, w, h;
  if (s.mode == ShadowStyle::Inset) { x = s.box[0]; y = s.box[1]; w = s.box[2]; h = s.box[3]; }
  else {
    float e = 3 * s.sigma + 1;
    x = s.rect[0] - e; y = s.rect[1] - e; w = s.rect[2] + 2 * e; h = s.rect[3] + 2 * e;
  }
  if (w <= 0 || h <= 0) return;
  ShadowStyle local = s; // rects relative to the quad
  local.rect[0] -= x; local.rect[1] -= y;
  local.box[0] -= x; local.box[1] -= y;
  Cmd c{Kind::Shadow, mat4Mul(model, mat4Translate(x, y)), {}};
  c.box.width = w;
  c.box.height = h;
  c.glyphs = uint32_t(shadows_.size());
  c.hash = mix(1469598103934665603ull, &local, sizeof local);
  if (record(c, 0, 0, w, h)) shadows_.push_back(local);
}

void GLPainter::drawGradient(const Mat4& model, float w, float h, const float radii[4], const GradientStyle& g,
                             float opacity) {
  if (!gradientProgram_ || g.count < 1 || opacity <= 0.001f || w <= 0 || h <= 0) return;
  Cmd c{Kind::Gradient, model, {}};
  c.box.width = w;
  c.box.height = h;
  std::copy(radii, radii + 4, c.box.radii);
  c.opacity = opacity;
  c.glyphs = uint32_t(gradients_.size());
  c.hash = mix(1469598103934665603ull, &g, sizeof g);
  if (record(c, 0, 0, w, h)) gradients_.push_back(g);
}

void GLPainter::drawGlyphs(const Mat4& model, const std::vector<GlyphQuad>& glyphs, float opacity) {
  if (glyphs.empty() || opacity <= 0.001f) return;
  float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
  uint64_t h = 1469598103934665603ull;
  for (const auto& g : glyphs) {
    h = mix(h, &g, sizeof g);
    const AtlasEntry* e = atlasLookup(g.face, g.glyph, g.pixelSize); // cached; rasterised once
    if (!e || e->w == 0) continue;
    float gx = std::round(g.x) + e->left, gy = std::round(g.y) - e->top;
    x0 = std::min(x0, gx); y0 = std::min(y0, gy); x1 = std::max(x1, gx + e->w); y1 = std::max(y1, gy + e->h);
  }
  if (x0 > x1) return;
  if (glyphsUsed_ == glyphPool_.size()) glyphPool_.emplace_back();
  glyphPool_[glyphsUsed_] = glyphs;
  Cmd c{Kind::Glyphs, model, {}};
  c.opacity = opacity;
  c.glyphs = uint32_t(glyphsUsed_);
  c.hash = h;
  if (record(c, x0, y0, x1, y1)) glyphsUsed_++;
}

// ---- drawing ----

bool GLPainter::ensureTarget() {
  if (fboFailed_ || !blitProgram_) return false;
  if (fbo_ && fboW_ == fbWidth_ && fboH_ == fbHeight_) return true;
  if (fbo_) { glDeleteFramebuffers(1, &fbo_); glDeleteTextures(1, &fboTex_); fbo_ = fboTex_ = 0; }
  glGenTextures(1, &fboTex_);
  glBindTexture(GL_TEXTURE_2D, fboTex_);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, fbWidth_, fbHeight_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glGenFramebuffers(1, &fbo_);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fboTex_, 0);
  GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  if (st != GL_FRAMEBUFFER_COMPLETE) {
    std::fprintf(stderr, "[gl] retained framebuffer incomplete (0x%x): full redraws\n", st);
    glDeleteFramebuffers(1, &fbo_);
    glDeleteTextures(1, &fboTex_);
    fbo_ = fboTex_ = 0;
    fboFailed_ = true;
    return false;
  }
  fboW_ = fbWidth_;
  fboH_ = fbHeight_;
  needFull_ = true;
  std::printf("[gl] partial redraw: retained %dx%d framebuffer (%d MB)\n", fboW_, fboH_, fboW_ * fboH_ * 4 >> 20);
  return true;
}

using Rect = std::array<int, 4>; // x0, y0, x1, y1
static long area(const Rect& r) { return long(r[2] - r[0]) * (r[3] - r[1]); }
static Rect unite(const Rect& a, const Rect& b) {
  return {std::min(a[0], b[0]), std::min(a[1], b[1]), std::max(a[2], b[2]), std::max(a[3], b[3])};
}
// Adds r to a few rects: merged into the one it grows least, unless a separate rect is cheaper.
static void addDamage(std::vector<Rect>& rs, const Rect& r) {
  constexpr size_t kMax = 4;
  int best = -1;
  long bestGrow = 0;
  for (size_t i = 0; i < rs.size(); ++i) {
    long grow = area(unite(rs[i], r)) - area(rs[i]);
    if (best < 0 || grow < bestGrow) { best = int(i); bestGrow = grow; }
  }
  if (best >= 0 && (bestGrow <= area(r) / 2 || rs.size() >= kMax)) {
    rs[best] = unite(rs[best], r);
    for (size_t i = 0; i < rs.size(); ++i) // the grown rect may now overlap another
      if (int(i) != best && !(rs[i][2] <= rs[best][0] || rs[i][0] >= rs[best][2] || rs[i][3] <= rs[best][1] || rs[i][1] >= rs[best][3])) {
        Rect u = unite(rs[best], rs[i]);
        rs.erase(rs.begin() + i);
        if (int(i) < best) best--;
        rs[best] = u;
        i = size_t(-1);
      }
  } else {
    rs.push_back(r);
  }
}

bool GLPainter::endFrame() {
  const bool retained = !windowPreserved_ && ensureTarget();
  const Rect screen{0, 0, fbWidth_, fbHeight_};
  std::vector<Rect> damage;
  bool full = needFull_ || forceFull_ || !(retained || windowPreserved_) ||
              std::memcmp(&clear_, &prevClear_, sizeof clear_) != 0;
  if (!full) {
    // calls in one frame and not the other (as multisets of hashes)
    std::unordered_map<uint64_t, int> prev, cur;
    for (const auto& c : prevCmds_) prev[c.hash]++;
    for (const auto& c : cmds_) cur[c.hash]++;
    for (const auto& c : prevCmds_)
      if (auto it = cur.find(c.hash); it != cur.end() && it->second > 0) it->second--;
      else addDamage(damage, {c.bbox[0], c.bbox[1], c.bbox[2], c.bbox[3]});
    for (const auto& c : cmds_)
      if (auto it = prev.find(c.hash); it != prev.end() && it->second > 0) it->second--;
      else addDamage(damage, {c.bbox[0], c.bbox[1], c.bbox[2], c.bbox[3]});
    long sum = 0;
    for (const auto& r : damage) sum += area(r);
    if (sum > area(screen) * 6 / 10) full = true; // most of the screen: one pass is cheaper
  }
  if (full) damage = {screen};
  prevCmds_.swap(cmds_);
  prevClear_ = clear_;
  needFull_ = false;
  long sum = 0;
  for (const auto& r : damage) sum += area(r);
  lastDamage_ = float(sum) / float(std::max(1L, area(screen)));
  if (damage.empty()) return false; // nothing changed: keep showing the last frame

  bindTarget({retained ? fbo_ : 0, 0, 0, 1, fbWidth_, fbHeight_});
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); // premultiplied alpha
  glEnable(GL_SCISSOR_TEST);
  glClearColor(clear_.r, clear_.g, clear_.b, clear_.a);
  for (const Rect& d : damage) {
    glScissorTopLeft(d[0], d[1], d[2] - d[0], d[3] - d[1]);
    glClearColor(clear_.r, clear_.g, clear_.b, clear_.a); // (a blur layer clears to transparent)
    glClear(GL_COLOR_BUFFER_BIT);
    for (const Cmd& c : prevCmds_) { // (this frame's, swapped above)
      int x0 = std::max(c.bbox[0], d[0]), y0 = std::max(c.bbox[1], d[1]);
      int x1 = std::min(c.bbox[2], d[2]), y1 = std::min(c.bbox[3], d[3]);
      if (x0 >= x1 || y0 >= y1) continue;
      execCmd(c, x0, y0, x1, y1);
    }
  }
  glDisable(GL_SCISSOR_TEST);
  if (retained) { // copy the retained frame to the window, alpha included (the video plane)
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_BLEND);
    glUseProgram(blitProgram_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, fboTex_);
    glUniform1i(bTex_, 0);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glEnable(GL_BLEND);
    boxActive_ = false;
  }
  static const float kNoClip[8] = {0, 0, -1, -1, 0, 0, 0, 0};
  curClip_ = kNoClip;
  curFilter_ = nullptr;
  if (showDamage_ && !windowPreserved_) { // red outlines (on the window only, so they don't stay)
    proj_ = {2.0f / fbWidth_, 0, 0, 0, 0, -2.0f / fbHeight_, 0, 0, 0, 0, -1.0f / 4096.0f, 0, -1, 1, 0, 1};
    for (const Rect& d : damage) {
      BoxStyle b;
      b.width = float(d[2] - d[0]);
      b.height = float(d[3] - d[1]);
      b.border = {1, 0, 0, 1};
      for (float& w : b.borderWidths) w = 3;
      execBox(mat4Translate(float(d[0]), float(d[1])), b);
    }
  }
  return true;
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
