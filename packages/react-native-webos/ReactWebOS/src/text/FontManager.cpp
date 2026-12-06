#include "FontManager.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_SYNTHESIS_H
#include FT_TRUETYPE_TABLES_H
#include <dirent.h>
#include <sys/stat.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <dlfcn.h>

namespace rnwebos {

// --- HarfBuzz, resolved at runtime. Only the stable C ABI used here is declared.
namespace hb {
struct GlyphInfo { uint32_t codepoint, mask, cluster, var1, var2; };
struct GlyphPosition { int32_t x_advance, y_advance, x_offset, y_offset; uint32_t var; };
struct Api {
  void* (*buffer_create)();
  void (*buffer_destroy)(void*);
  void (*buffer_add_utf32)(void*, const uint32_t*, int, unsigned, int);
  void (*buffer_guess_segment_properties)(void*);
  void (*buffer_set_direction)(void*, int); // HB_DIRECTION_LTR 4, RTL 5
  void (*shape)(void*, void*, const void*, unsigned);
  GlyphInfo* (*buffer_get_glyph_infos)(void*, unsigned*);
  GlyphPosition* (*buffer_get_glyph_positions)(void*, unsigned*);
  void* (*ft_font_create_referenced)(FT_Face);
  void (*ft_font_changed)(void*);
  bool ok = false;
};
static const Api& api() {
  static Api a = [] {
    Api x{};
    void* h = dlopen("libharfbuzz.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!h) { std::fprintf(stderr, "[font] HarfBuzz not available: simple shaping only\n"); return x; }
#define HB_SYM(f) x.f = reinterpret_cast<decltype(x.f)>(dlsym(h, "hb_" #f))
    HB_SYM(buffer_create); HB_SYM(buffer_destroy); HB_SYM(buffer_add_utf32);
    HB_SYM(buffer_guess_segment_properties); HB_SYM(shape); HB_SYM(buffer_get_glyph_infos);
    HB_SYM(buffer_get_glyph_positions); HB_SYM(ft_font_create_referenced); HB_SYM(ft_font_changed);
    HB_SYM(buffer_set_direction);
#undef HB_SYM
    x.ok = x.buffer_create && x.buffer_destroy && x.buffer_add_utf32 && x.buffer_guess_segment_properties &&
           x.shape && x.buffer_get_glyph_infos && x.buffer_get_glyph_positions && x.ft_font_create_referenced &&
           x.ft_font_changed;
    return x;
  }();
  return a;
}
} // namespace hb

bool FontManager::shape(int face, const std::u32string& text, float px, std::vector<ShapedGlyph>& out, bool rtl) {
  const auto& a = hb::api();
  if (!a.ok || face < 0 || text.empty()) return false;
  std::lock_guard lock(mutex_);
  Face& f = faces_[face];
  setSize(f.ft, px);
  if (!f.hbFont) f.hbFont = a.ft_font_create_referenced(f.ft);
  else a.ft_font_changed(f.hbFont); // picks up the size just set
  if (!f.hbFont) return false;
  void* buf = a.buffer_create();
  a.buffer_add_utf32(buf, reinterpret_cast<const uint32_t*>(text.data()), int(text.size()), 0, int(text.size()));
  if (a.buffer_set_direction) a.buffer_set_direction(buf, rtl ? 5 : 4); // the bidi algorithm decides
  a.buffer_guess_segment_properties(buf);                                // script and language
  a.shape(f.hbFont, buf, nullptr, 0);
  unsigned n = 0, m = 0;
  hb::GlyphInfo* info = a.buffer_get_glyph_infos(buf, &n);
  hb::GlyphPosition* pos = a.buffer_get_glyph_positions(buf, &m);
  out.clear();
  const float emboldenExtra = f.syntheticBold ? px / 24.0f : 0; // FT_GlyphSlot_Embolden widens glyphs
  for (unsigned i = 0; i < n && i < m; ++i)
    out.push_back({info[i].codepoint, pos[i].x_advance / 64.0f + (pos[i].x_advance ? emboldenExtra : 0),
                   pos[i].x_offset / 64.0f, pos[i].y_offset / 64.0f, info[i].cluster});
  a.buffer_destroy(buf);
  return true;
}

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
  indexAppFonts();
}

static std::string lower(std::string s) {
  for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

static bool os2Italic(FT_Face f) {
  auto* os2 = static_cast<TT_OS2*>(FT_Get_Sfnt_Table(f, FT_SFNT_OS2));
  return os2 && (os2->fsSelection & 1); // ITALIC
}

// The app's fonts (webos/fonts/ and the react-native.config.js `assets` the CLI packages into
// fonts/): each file's family, PostScript name, weight (OS/2 usWeightClass) and italic flag, so
// fontFamily can name a family (iOS: 'Inter' + fontWeight), a PostScript name ('Inter-Bold') or a
// file ('Inter-Bold', Android's convention).
void FontManager::indexAppFonts() {
  appFonts_.clear();
  if (!ft_ || appDir_.empty()) return;
  std::string dir = appDir_ + "/fonts/";
  DIR* d = opendir(dir.c_str());
  if (!d) return;
  while (dirent* e = readdir(d)) {
    std::string name = e->d_name;
    std::string ext = name.size() > 4 ? lower(name.substr(name.size() - 4)) : "";
    if (ext != ".ttf" && ext != ".otf") continue;
    FT_Face f = nullptr;
    if (FT_New_Face(ft_, (dir + name).c_str(), 0, &f) != 0) {
      std::fprintf(stderr, "[font] %s: not a font FreeType can open\n", name.c_str());
      continue;
    }
    AppFont a{dir + name, lower(f->family_name ? f->family_name : ""), "", lower(name.substr(0, name.size() - 4)),
              (f->style_flags & FT_STYLE_FLAG_BOLD) ? 700 : 400, (f->style_flags & FT_STYLE_FLAG_ITALIC) != 0,
              f->family_name ? f->family_name : ""};
    if (const char* ps = FT_Get_Postscript_Name(f)) a.postscript = lower(ps);
    if (auto* os2 = static_cast<TT_OS2*>(FT_Get_Sfnt_Table(f, FT_SFNT_OS2)); os2 && os2->usWeightClass >= 1 && os2->usWeightClass <= 1000)
      a.weight = os2->usWeightClass;
    if (os2Italic(f)) a.italic = true;
    std::printf("[font] app font %s: family '%s' weight %d%s (%s)\n", name.c_str(), f->family_name ? f->family_name : "",
                a.weight, a.italic ? " italic" : "", a.postscript.c_str());
    FT_Done_Face(f);
    appFonts_.push_back(std::move(a));
  }
  closedir(d);
}

bool FontManager::registerFont(const std::string& family, const std::string& path) {
  std::lock_guard lock(mutex_);
  if (!ft_ || family.empty()) return false;
  FT_Face f = nullptr;
  if (FT_New_Face(ft_, path.c_str(), 0, &f) != 0) {
    std::fprintf(stderr, "[font] %s: not a font FreeType can open\n", path.c_str());
    return false;
  }
  // matched by name, as a file name is (resolveAppFont), with the face's own weight and style
  AppFont a{path, lower(f->family_name ? f->family_name : ""), "", lower(family), 400, false, family};
  if (auto* os2 = static_cast<TT_OS2*>(FT_Get_Sfnt_Table(f, FT_SFNT_OS2)); os2 && os2->usWeightClass >= 1 && os2->usWeightClass <= 1000)
    a.weight = os2->usWeightClass;
  a.italic = os2Italic(f);
  FT_Done_Face(f);
  appFonts_.erase(std::remove_if(appFonts_.begin(), appFonts_.end(), [&](const AppFont& o) { return o.file == a.file; }),
                  appFonts_.end());
  appFonts_.push_back(std::move(a));
  byRequest_.clear(); // (requests for it made before it loaded fell back to the default face)
  std::printf("[font] loaded '%s' (%s)\n", family.c_str(), path.c_str());
  return true;
}

std::vector<std::pair<std::string, std::string>> FontManager::vectorFonts() {
  std::lock_guard lock(mutex_);
  std::vector<std::pair<std::string, std::string>> out;
  for (const char* n : {"LG_Smart_UI-Regular.ttf", "LG_Display-Regular.ttf", "DroidSans.ttf"}) {
    std::string p = std::string(kSystemFontDir) + n;
    struct stat st;
    if (stat(p.c_str(), &st) == 0) { out.push_back({"sans-serif", p}); break; }
  }
  std::unordered_map<std::string, const AppFont*> best;
  for (const auto& a : appFonts_) {
    auto& b = best[a.family];
    auto score = [](const AppFont* f) { return (f->italic ? 1000 : 0) + std::abs(f->weight - 400); };
    if (!b || score(&a) < score(b)) b = &a;
  }
  for (const auto& [family, f] : best) out.push_back({f->familyName, f->path});
  return out;
}

// The best of the app's faces for a request, as CSS matches: a PostScript or file name is that
// face; a family gets the right style first (italic), then the nearest weight (heavier for bold
// requests, lighter for light ones), emboldened/slanted by FreeType when it has no such face.
int FontManager::resolveAppFont(const FontRequest& req) {
  if (appFonts_.empty() || req.family.empty()) return -1;
  const std::string want = lower(req.family);
  for (const auto& a : appFonts_)
    if (a.postscript == want || a.file == want) return openFace(a.path);
  const AppFont* best = nullptr;
  float bestScore = 0;
  for (const auto& a : appFonts_) {
    if (a.family != want) continue;
    float score = (a.italic != req.italic ? 10000.0f : 0.0f) + float(std::abs(a.weight - req.weight));
    if (req.weight >= 500 ? a.weight < req.weight : a.weight > req.weight) score += 0.5f; // CSS's direction
    if (!best || score < bestScore) { best = &a; bestScore = score; }
  }
  if (!best) return -1;
  return openFace(best->path, req.weight >= 600 && best->weight < 600, req.italic && !best->italic);
}

int FontManager::openFace(const std::string& path, bool bold, bool oblique) {
  std::string key = path + (bold ? "#b" : "") + (oblique ? "#i" : "");
  if (auto it = byPath_.find(key); it != byPath_.end()) return it->second;
  if (!ft_ || !exists(path)) return -1;
  FT_Face f = nullptr;
  if (auto base = byPath_.find(path); base != byPath_.end()) f = faces_[base->second].ft; // share the FT_Face
  else if (FT_New_Face(ft_, path.c_str(), 0, &f) != 0) return -1;
  faces_.push_back({f, bold, oblique});
  int id = int(faces_.size()) - 1;
  byPath_[key] = id;
  if (!bold && !oblique) byPath_[path] = id;
  return id;
}

// Loads a glyph into the face's slot, applying synthetic bold/oblique when the TV has no real face.
void FontManager::loadGlyph(const Face& f, uint32_t glyph, int flags) {
  if (FT_Load_Glyph(f.ft, glyph, flags) != 0) return;
  if (f.syntheticOblique) FT_GlyphSlot_Oblique(f.ft->glyph);
  if (f.syntheticBold) FT_GlyphSlot_Embolden(f.ft->glyph);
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
  // System fonts. Real weights/italics first; when a firmware lacks them (older releases ship fewer
  // LG Smart UI files), the regular face is emboldened/slanted by FreeType instead.
  const bool wantBold = req.weight >= 600, wantItalic = req.italic;
  struct Cand { std::string path; bool bold, oblique; };
  std::vector<Cand> sys;
  std::string dir = kSystemFontDir;
  std::string lg = dir + "LG_Smart_UI-" + lgWeightName(req.weight);
  if (wantItalic) sys.push_back({lg + "Oblique.ttf", false, false});
  sys.push_back({lg + ".ttf", false, wantItalic});
  if (wantBold) {
    for (const char* w : {"Bold", "SemiBold"}) {
      if (wantItalic) sys.push_back({dir + "LG_Smart_UI-" + w + "Oblique.ttf", false, false});
      sys.push_back({dir + "LG_Smart_UI-" + w + ".ttf", false, wantItalic});
    }
    sys.push_back({dir + "DroidSans-Bold.ttf", false, wantItalic});
  }
  for (const char* n : {"LG_Smart_UI-Regular.ttf", "LG_Display-Regular.ttf", "DroidSans.ttf", "DroidSansFallback.ttf"})
    sys.push_back({dir + n, wantBold, wantItalic});
  // Android's generic families, from the TV's own fonts (the caption fonts among them: Android's
  // caption styles name these families), ahead of the default face; emboldened/slanted as asked.
  static const std::pair<const char*, std::vector<const char*>> kGeneric[] = {
      {"serif", {"Tinos-Regular.ttf", "DroidSerif-Regular.ttf", "font2_timesnewroman.ttf"}},
      {"monospace", {"DroidSansMono.ttf", "font3_helvetica.ttf"}},
      {"serif-monospace", {"font1_courier.ttf", "DroidSansMono.ttf"}},
      {"casual", {"font5_casual.ttf"}},
      {"cursive", {"font6_cursive.ttf"}},
      {"sans-serif-smallcaps", {"font7_smallcapital.ttf"}},
  };
  const std::string fam = lower(req.family);
  std::vector<Cand> generic;
  if (fam == "sans-serif-condensed") {
    generic.push_back({dir + "LG_Smart_UI_Condensed-" + lgWeightName(req.weight) + ".ttf", false, wantItalic});
    generic.push_back({dir + "LG_Smart_UI_Condensed-Regular.ttf", wantBold, wantItalic});
  }
  for (const auto& [name, files] : kGeneric)
    if (fam == name)
      for (const char* n : files) generic.push_back({dir + n, wantBold, wantItalic});
  sys.insert(sys.begin(), generic.begin(), generic.end());

  int face = -1;
  for (auto& c : candidates)
    if ((face = openFace(c)) >= 0) break;
  if (face < 0) face = resolveAppFont(req);
  if (face < 0)
    for (auto& c : sys)
      if ((face = openFace(c.path, c.bold, c.oblique)) >= 0) break;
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
    FT_UInt gi = FT_Get_Char_Index(faces_[f].ft, cp);
    if (!gi) return false;
    setSize(faces_[f].ft, px);
    loadGlyph(faces_[f], gi, FT_LOAD_DEFAULT);
    info = {f, gi, faces_[f].ft->glyph->advance.x / 64.0f};
    return true;
  };
  if (!tryFace(primary)) {
    bool found = false;
    for (int f : fallbacks())
      if (f != primary && (found = tryFace(f))) break;
    if (!found && !tryFace(primary)) { // tofu: primary's .notdef
      if (primary >= 0) {
        setSize(faces_[primary].ft, px);
        loadGlyph(faces_[primary], 0, FT_LOAD_DEFAULT);
        info = {primary, 0, faces_[primary].ft->glyph->advance.x / 64.0f};
      }
    }
  }
  glyphCache_[key] = info;
  return info;
}

float FontManager::kerning(int face, uint32_t l, uint32_t r, float px) {
  std::lock_guard lock(mutex_);
  if (face < 0 || !FT_HAS_KERNING(faces_[face].ft)) return 0;
  setSize(faces_[face].ft, px);
  FT_Vector k;
  if (FT_Get_Kerning(faces_[face].ft, l, r, FT_KERNING_DEFAULT, &k) != 0) return 0;
  return k.x / 64.0f;
}

FontMetrics FontManager::metrics(int face, float px) {
  std::lock_guard lock(mutex_);
  if (face < 0) return {px * 0.8f, px * 0.2f, px * 1.2f};
  FT_Face f = faces_[face].ft;
  setSize(f, px);
  float asc = f->size->metrics.ascender / 64.0f;
  float desc = -f->size->metrics.descender / 64.0f;
  float h = f->size->metrics.height / 64.0f;
  return {asc, desc, std::max(h, asc + desc)};
}

bool FontManager::rasterize(int face, uint32_t glyph, float px, GlyphBitmap& out) {
  std::lock_guard lock(mutex_);
  if (face < 0) return false;
  FT_Face f = faces_[face].ft;
  setSize(f, px);
  if (FT_Load_Glyph(f, glyph, FT_LOAD_DEFAULT | FT_LOAD_TARGET_LIGHT) != 0) return false;
  if (faces_[face].syntheticOblique) FT_GlyphSlot_Oblique(f->glyph);
  if (faces_[face].syntheticBold) FT_GlyphSlot_Embolden(f->glyph);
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
