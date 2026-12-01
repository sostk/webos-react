#include "FontManager.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <sys/stat.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rnwebos {

static const char* kSystemFontDir = "/usr/share/fonts/";

static bool exists(const std::string& p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

FontManager& FontManager::shared() {
  static FontManager* m = new FontManager(); // never destroyed: used from several threads at exit
  return *m;
}

FontManager::FontManager() {
  if (FT_Init_FreeType(&ft_) != 0) std::fprintf(stderr, "[font] FreeType init failed\n");
}

void FontManager::setAppDir(const std::string& dir) {
  std::lock_guard lock(mutex_);
  appDir_ = dir;
}

int FontManager::openFace(const std::string& path) {
  if (auto it = byPath_.find(path); it != byPath_.end()) return it->second;
  if (!ft_ || !exists(path)) return -1;
  FT_Face f = nullptr;
  if (FT_New_Face(ft_, path.c_str(), 0, &f) != 0) return -1;
  faces_.push_back(f);
  int id = int(faces_.size()) - 1;
  byPath_[path] = id;
  return id;
}

static const char* lgWeightName(int w) {
  if (w <= 300) return "Light";
  if (w <= 500) return "Regular";
  if (w <= 600) return "SemiBold";
  return "Bold";
}

int FontManager::resolve(const FontRequest& req) {
  std::lock_guard lock(mutex_);
  std::string key = req.family + "/" + std::to_string(req.weight) + (req.italic ? "i" : "");
  if (auto it = byRequest_.find(key); it != byRequest_.end()) return it->second;

  std::vector<std::string> candidates;
  if (!req.family.empty() && !appDir_.empty()) {
    static const char* names[] = {"", "Thin", "ExtraLight", "Light", "Regular", "Medium", "SemiBold", "Bold", "ExtraBold", "Black"};
    int idx = std::clamp(req.weight / 100, 1, 9);
    std::string base = appDir_ + "/fonts/" + req.family;
    if (req.italic) candidates.push_back(base + "-" + names[idx] + "Italic.ttf");
    candidates.push_back(base + "-" + names[idx] + ".ttf");
    candidates.push_back(base + ".ttf");
    candidates.push_back(base + ".otf");
  }
  std::string lg = std::string(kSystemFontDir) + "LG_Smart_UI-" + lgWeightName(req.weight);
  if (req.italic) candidates.push_back(lg + "Oblique.ttf");
  candidates.push_back(lg + ".ttf");
  candidates.push_back(std::string(kSystemFontDir) + "LG_Smart_UI-Regular.ttf");
  candidates.push_back(std::string(kSystemFontDir) + "DroidSans.ttf");
  candidates.push_back(std::string(kSystemFontDir) + "DroidSansFallback.ttf");

  int face = -1;
  for (auto& c : candidates)
    if ((face = openFace(c)) >= 0) break;
  if (face < 0) std::fprintf(stderr, "[font] no font found for '%s'\n", req.family.c_str());
  byRequest_[key] = face;
  return face;
}

std::vector<int> FontManager::fallbacks() {
  if (!fallbacksLoaded_) {
    fallbacksLoaded_ = true;
    for (const char* n : {"LG_Smart_UI_Devanagari.ttf", "LG_Smart_UI_AR_HE_TH-Regular.ttf", "LG_Smart_UI_Bengali.ttf",
                          "LG_Smart_UI_Gujarati.ttf", "LG_Smart_UI_Gurmukhi.ttf", "LG_Smart_UI_Kannada.ttf",
                          "LG_Smart_UI_Amharic.ttf", "DroidSans.ttf", "DroidSansThai-Regular.ttf",
                          "DroidSansArmenian.ttf", "LG_Smart_UI_JP.ttf", "DroidSansFallback.ttf", "LG_Smart_UI_Dingbat.ttf"}) {
      int f = openFace(std::string(kSystemFontDir) + n);
      if (f >= 0) fallbackFaces_.push_back(f);
    }
  }
  return fallbackFaces_;
}

void FontManager::setSize(FT_Face f, float px) {
  FT_Set_Pixel_Sizes(f, 0, FT_UInt(std::lround(px)));
}

GlyphInfo FontManager::glyph(int primary, uint32_t cp, float px) {
  std::lock_guard lock(mutex_);
  GlyphKey key{primary, cp, int(std::lround(px * 4))};
  if (auto it = glyphCache_.find(key); it != glyphCache_.end()) return it->second;
  GlyphInfo info;
  auto tryFace = [&](int f) {
    if (f < 0) return false;
    FT_UInt gi = FT_Get_Char_Index(faces_[f], cp);
    if (!gi) return false;
    setSize(faces_[f], px);
    if (FT_Load_Glyph(faces_[f], gi, FT_LOAD_DEFAULT) != 0) return false;
    info = {f, gi, faces_[f]->glyph->advance.x / 64.0f};
    return true;
  };
  if (!tryFace(primary)) {
    bool found = false;
    for (int f : fallbacks())
      if (f != primary && (found = tryFace(f))) break;
    if (!found && !tryFace(primary)) { // tofu: primary's .notdef
      if (primary >= 0) {
        setSize(faces_[primary], px);
        FT_Load_Glyph(faces_[primary], 0, FT_LOAD_DEFAULT);
        info = {primary, 0, faces_[primary]->glyph->advance.x / 64.0f};
      }
    }
  }
  glyphCache_[key] = info;
  return info;
}

float FontManager::kerning(int face, uint32_t l, uint32_t r, float px) {
  std::lock_guard lock(mutex_);
  if (face < 0 || !FT_HAS_KERNING(faces_[face])) return 0;
  setSize(faces_[face], px);
  FT_Vector k;
  if (FT_Get_Kerning(faces_[face], l, r, FT_KERNING_DEFAULT, &k) != 0) return 0;
  return k.x / 64.0f;
}

FontMetrics FontManager::metrics(int face, float px) {
  std::lock_guard lock(mutex_);
  if (face < 0) return {px * 0.8f, px * 0.2f, px * 1.2f};
  FT_Face f = faces_[face];
  setSize(f, px);
  float asc = f->size->metrics.ascender / 64.0f;
  float desc = -f->size->metrics.descender / 64.0f;
  float h = f->size->metrics.height / 64.0f;
  return {asc, desc, std::max(h, asc + desc)};
}

bool FontManager::rasterize(int face, uint32_t glyph, float px, GlyphBitmap& out) {
  std::lock_guard lock(mutex_);
  if (face < 0) return false;
  FT_Face f = faces_[face];
  setSize(f, px);
  if (FT_Load_Glyph(f, glyph, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT) != 0) return false;
  if (FT_Render_Glyph(f->glyph, FT_RENDER_MODE_NORMAL) != 0) return false;
  const FT_Bitmap& bm = f->glyph->bitmap;
  out.width = int(bm.width);
  out.height = int(bm.rows);
  out.left = f->glyph->bitmap_left;
  out.top = f->glyph->bitmap_top;
  out.pixels.resize(size_t(out.width) * out.height);
  for (int y = 0; y < out.height; ++y)
    for (int x = 0; x < out.width; ++x)
      out.pixels[size_t(y) * out.width + x] = bm.buffer[y * bm.pitch + x];
  return true;
}

} // namespace rnwebos
