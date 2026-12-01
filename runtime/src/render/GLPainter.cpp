#include "GLPainter.h"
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
  return true;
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
  glUseProgram(program_);
  glUniformMatrix4fv(uProj_, 1, GL_FALSE, proj_.data());
  glBindBuffer(GL_ARRAY_BUFFER, vbo_);
  glEnableVertexAttribArray(aPos_);
  glVertexAttribPointer(aPos_, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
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
  glUniformMatrix4fv(uModel_, 1, GL_FALSE, model.data());
  glUniform2f(uSize_, s.width, s.height);
  glUniform4f(uFill_, f.r, f.g, f.b, f.a);
  glUniform4f(uBorder_, b.r, b.g, b.b, b.a);
  glUniform4f(uRadii_, s.radii[0], s.radii[1], s.radii[2], s.radii[3]);
  glUniform4f(uWidths_, s.borderWidths[0], s.borderWidths[1], s.borderWidths[2], s.borderWidths[3]);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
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
