// Fonts for React Native text on webOS, via the TV's FreeType (libfreetype.so.6 on every release).
// Families resolve to the app's own fonts (<app>/fonts/<Family>-<Weight>.ttf) first, then to the
// TV's LG Smart UI family, with per-codepoint fallback to script fonts (Devanagari, Thai, CJK...).
// Thread-safe: layout runs on the JS thread, rasterisation on the UI thread.
#pragma once
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

typedef struct FT_LibraryRec_* FT_Library;
typedef struct FT_FaceRec_* FT_Face;

namespace rnwebos {

struct FontRequest {
  std::string family; // "" = system default
  int weight = 400;   // 100..900
  bool italic = false;
};

struct GlyphInfo {
  int face = -1;         // index into FontManager faces
  uint32_t glyph = 0;    // glyph index in that face
  float advance = 0;     // pixels at the requested size
};

struct ShapedGlyph {
  uint32_t glyph;
  float xAdvance, xOffset, yOffset; // pixels
  uint32_t cluster;                 // index of the first code point of its cluster
};

struct FontMetrics { float ascender, descender, lineHeight; }; // pixels, descender positive

struct GlyphBitmap {
  int width = 0, height = 0, left = 0, top = 0; // top = bearing above baseline
  std::vector<uint8_t> pixels;                 // 8-bit coverage
};

class FontManager {
 public:
  static FontManager& shared();
  void setAppDir(const std::string& dir);
  std::string appDir() { std::lock_guard lock(mutex_); return appDir_; }
  // A font file the app loads at run time (expo-font's loadAsync / useFonts), as fontFamily
  // `family`; false if FreeType can't open it.
  bool registerFont(const std::string& family, const std::string& path);

  // Primary face for a request.
  int resolve(const FontRequest& req);
  // Glyph for codepoint at pixel size, falling back through script fonts when the primary face lacks it.
  GlyphInfo glyph(int primaryFace, uint32_t codepoint, float pixelSize);
  float kerning(int face, uint32_t left, uint32_t right, float pixelSize);
  FontMetrics metrics(int face, float pixelSize);
  bool rasterize(int face, uint32_t glyph, float pixelSize, GlyphBitmap& out);
  // Complex-script shaping with the TV's HarfBuzz (dlopen'd: older releases may lack it).
  // Returns false when HarfBuzz is unavailable; callers then lay out one glyph per code point.
  // rtl: shape right-to-left (glyphs come back in visual order, clusters descending)
  bool shape(int face, const std::u32string& text, float pixelSize, std::vector<ShapedGlyph>& out, bool rtl = false);
  // Fonts for SVG text (ThorVG): (family, file), the TV's UI font first (the fallback for unknown
  // families), then each of the app's families once, by its face nearest regular.
  std::vector<std::pair<std::string, std::string>> vectorFonts();

 private:
  FontManager();
  int openFace(const std::string& path, bool bold = false, bool oblique = false); // -1 if missing
  void setSize(FT_Face f, float px);
  std::vector<int> fallbacks();
  // The app's own fonts (<app>/fonts/*.ttf|otf), indexed at start by their names and style.
  struct AppFont { std::string path, family, postscript, file; int weight; bool italic; std::string familyName; }; // names lower case but familyName
  std::vector<AppFont> appFonts_;
  void indexAppFonts();
  int resolveAppFont(const FontRequest& req);

  std::recursive_mutex mutex_;
  FT_Library ft_ = nullptr;
  std::string appDir_;
  struct Face { FT_Face ft; bool syntheticBold; bool syntheticOblique; void* hbFont = nullptr; };
  std::vector<Face> faces_;
  void loadGlyph(const Face& f, uint32_t glyph, int flags);
  std::unordered_map<std::string, int> byPath_;
  std::unordered_map<std::string, int> byRequest_;
  std::vector<int> fallbackFaces_;
  bool fallbacksLoaded_ = false;
  struct GlyphKey {
    int face; uint32_t cp; int size;
    bool operator==(const GlyphKey& o) const { return face == o.face && cp == o.cp && size == o.size; }
  };
  struct GlyphKeyHash {
    size_t operator()(const GlyphKey& k) const { return (size_t(k.face) * 1000003u) ^ (size_t(k.cp) * 31u) ^ size_t(k.size); }
  };
  std::unordered_map<GlyphKey, GlyphInfo, GlyphKeyHash> glyphCache_;
};

} // namespace rnwebos
