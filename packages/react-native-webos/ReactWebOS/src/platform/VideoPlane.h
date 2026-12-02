// The TV's video plane, through LG's SDL extensions (resolved at runtime: webOS 5+ only).
#pragma once
#include <string>

namespace rnwebos {

class VideoPlane {
 public:
  static bool available();
  // Creates an exported video window; returns its id ("" if unavailable).
  static std::string createWindow();
  // Shows the video's src rect (its own pixels: 0,0,width,height) at dst (UI pixels, 1920x1080).
  static void setWindow(const std::string& id, int srcW, int srcH, int x, int y, int w, int h);
  static void destroyWindow(const std::string& id);
  // The window LG's NDL media library is to use for the player being set up. Before webOS 26,
  // NDL takes its window from SDL (SDL_webOSCreateExportedWindow): the interposers in
  // VideoPlane.cpp answer it with this one, so the video plays where our renderer places it.
  static void setWindowForMediaLibrary(const std::string& id);
};

} // namespace rnwebos
