// The TV's video plane, through LG's SDL extensions (resolved at runtime: webOS 5+ only).
#pragma once
#include <string>

namespace rnwebos {

class VideoPlane {
 public:
  static bool available();
  // Creates an exported video window; returns its id ("" if unavailable).
  // Windows are pooled: NDL keeps the window it saw at a player slot's init for the process
  // lifetime (init is never undone), so a window is reused, never destroyed.
  static std::string createWindow();
  // Shows the video's src rect (its own pixels: 0,0,width,height) at dst (UI pixels, 1920x1080).
  // resizeMode: where the picture goes in the view x, y, w, h (app space, 1920x1080) and which part
  // of the source (srcW x srcH) it shows. contain: whole picture, letterboxed; cover: fills the view,
  // source cropped; stretch: fills the view.
  enum class Fit { Contain, Cover, Stretch };
  static Fit fitFromString(const std::string& mode);
  struct Placement { double sx, sy, sw, sh; int x, y, w, h; };
  static Placement fit(Fit mode, int srcW, int srcH, int x, int y, int w, int h);
  // clip (x0, y0, x1, y1, UI pixels), if given: only that part shows (a page's video in a WebView).
  static void setWindow(const std::string& id, int srcW, int srcH, int x, int y, int w, int h, Fit mode = Fit::Contain,
                        const int* clip = nullptr);
  static void releaseWindow(const std::string& id); // back to the pool
  // The window LG's NDL media library is to use for the player being set up. Before webOS 26,
  // NDL takes its window from SDL (SDL_webOSCreateExportedWindow): the interposers in
  // VideoPlane.cpp answer it with this one, so the video plays where our renderer places it.
  static void setWindowForMediaLibrary(const std::string& id);
};

} // namespace rnwebos
