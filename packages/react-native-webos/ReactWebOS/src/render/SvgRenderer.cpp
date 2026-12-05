#include "SvgRenderer.h"
#include "ThorVG.h"
#include "../text/FontManager.h"
#include <fstream>
#include <iterator>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace facebook::react;

namespace rnwebos {

namespace {
// Largest texture: 1080p (8 MB); bigger views are drawn scaled up.
constexpr int kMaxPixels = 1920 * 1080;
}

SvgRenderer::~SvgRenderer() {
  for (auto& [tag, v] : views_) {
    if (v.out.texture) glDeleteTextures(1, &v.out.texture);
    release(v);
  }
}

// Frees the kept canvas (and its picture) and the shapes found in it.
void SvgRenderer::release(View& v) {
  if (v.canvas) {
    std::string error;
    if (const ThorVG* tvg = thorvg(appDir_, error)) tvg->tvg_canvas_destroy(static_cast<Tvg_Canvas>(v.canvas));
    v.canvas = nullptr;
  }
  v.pixels = {};
  v.paints.clear();
  if (!v.shapes.empty()) shapesChanged_ = true;
  v.shapes.clear();
}

void SvgRenderer::retain(const std::unordered_set<Tag>& mounted) {
  for (auto it = views_.begin(); it != views_.end();) {
    if (mounted.count(it->first)) { ++it; continue; }
    if (it->second.out.texture) glDeleteTextures(1, &it->second.out.texture);
    release(it->second);
    it = views_.erase(it);
  }
}

std::optional<Rect> SvgRenderer::bounds(Tag svgView, Tag element) const {
  auto v = views_.find(svgView);
  if (v == views_.end()) return std::nullopt;
  auto s = v->second.shapes.find(element);
  if (s == v->second.shapes.end()) return std::nullopt;
  return s->second;
}

bool SvgRenderer::hit(Tag svgView, Tag element, float fx, float fy) const {
  auto v = views_.find(svgView);
  if (v == views_.end()) return false;
  auto p = v->second.paints.find(element);
  if (p == v->second.paints.end()) return false;
  std::string error;
  const ThorVG* tvg = thorvg(appDir_, error);
  if (!tvg || !tvg->tvg_paint_intersects) return true; // its bounds, then
  // a few pixels around the point: thin strokes are hard to point at exactly
  const int r = 3;
  return tvg->tvg_paint_intersects(static_cast<Tvg_Paint>(p->second), int(fx * v->second.w) - r, int(fy * v->second.h) - r, 2 * r + 1, 2 * r + 1);
}

const SvgRenderer::Frame* SvgRenderer::frame(Tag tag, const std::string& doc, int width, int height,
                                             const std::vector<Tag>& pressable) {
  if (width <= 0 || height <= 0 || doc.empty()) return nullptr;
  if (long(width) * height > kMaxPixels) {
    float k = std::sqrt(float(kMaxPixels) / (float(width) * height));
    width = std::max(1, int(width * k));
    height = std::max(1, int(height * k));
  }
  View& v = views_[tag];
  if (v.doc == doc && v.w == width && v.h == height) return v.failed ? nullptr : &v.out;
  v.doc = doc;
  v.w = width;
  v.h = height;
  v.failed = true;
  release(v);
  static bool warned = false;
  std::string error;
  const ThorVG* tvg = thorvg(appDir_, error);
  if (!tvg) {
    if (!warned) std::fprintf(stderr, "[svg] react-native-svg: %s\n", error.c_str());
    warned = true;
    return nullptr;
  }
  // SVG text's fonts, once: given by family name, kept in memory for ThorVG (not copied)
  static bool fontsLoaded = false;
  if (!fontsLoaded) {
    fontsLoaded = true;
    static std::vector<std::vector<char>> fontData;
    for (const auto& [family, path] : FontManager::shared().vectorFonts()) {
      std::ifstream in(path, std::ios::binary);
      std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
      if (data.empty()) continue;
      fontData.push_back(std::move(data));
      auto& d = fontData.back();
      bool ok = tvg->tvg_font_load_data(family.c_str(), d.data(), uint32_t(d.size()), "ttf", false) == TVG_RESULT_SUCCESS;
      std::printf("[svg] text font '%s': %s%s\n", family.c_str(), path.c_str(), ok ? "" : " (ThorVG can't load it)");
    }
  }
  Tvg_Paint picture = tvg->tvg_picture_new();
  if (tvg->tvg_picture_load_data(picture, doc.data(), uint32_t(doc.size()), "svg", nullptr, true) != TVG_RESULT_SUCCESS) {
    std::fprintf(stderr, "[svg] %d: ThorVG can't read this SVG (%zu bytes): %.200s\n", int(tag), doc.size(), doc.c_str());
    tvg->tvg_paint_unref(picture, true);
    return nullptr;
  }
  tvg->tvg_picture_set_size(picture, float(width), float(height));
  std::vector<uint32_t> pixels(size_t(width) * height, 0);
  Tvg_Canvas canvas = tvg->tvg_swcanvas_create(TVG_ENGINE_OPTION_DEFAULT);
  // ABGR8888 as 32-bit words is R, G, B, A in memory (little endian), premultiplied: GL_RGBA
  tvg->tvg_swcanvas_set_target(canvas, pixels.data(), uint32_t(width), uint32_t(width), uint32_t(height),
                               TVG_COLORSPACE_ABGR8888);
  tvg->tvg_canvas_add(canvas, picture);
  tvg->tvg_canvas_draw(canvas, true);
  tvg->tvg_canvas_sync(canvas);
  // pressable elements: their bounds now, their shapes on demand (the canvas is kept for that)
  if (!pressable.empty() && tvg->tvg_picture_get_paint && tvg->tvg_accessor_generate_id && tvg->tvg_paint_get_aabb) {
    for (Tag e : pressable) {
      std::string id = "rnw" + std::to_string(e);
      Tvg_Paint paint = tvg->tvg_picture_get_paint(picture, tvg->tvg_accessor_generate_id(id.c_str()));
      float x, y, w, h;
      if (!paint || tvg->tvg_paint_get_aabb(paint, &x, &y, &w, &h) != TVG_RESULT_SUCCESS || w <= 0 || h <= 0) continue;
      v.paints[e] = paint;
      v.shapes[e] = Rect{{x / width, y / height}, {w / width, h / height}};
    }
  }
  if (!v.paints.empty()) {
    v.canvas = canvas;
    shapesChanged_ = true;
  } else {
    tvg->tvg_canvas_destroy(canvas); // and the picture with it
  }
  if (!v.out.texture) {
    glGenTextures(1, &v.out.texture);
    glBindTexture(GL_TEXTURE_2D, v.out.texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  } else {
    glBindTexture(GL_TEXTURE_2D, v.out.texture);
  }
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
  if (v.canvas) v.pixels = std::move(pixels); // the kept canvas's target
  v.out.version = ++versions_;
  v.failed = false;
  return &v.out;
}

} // namespace rnwebos
