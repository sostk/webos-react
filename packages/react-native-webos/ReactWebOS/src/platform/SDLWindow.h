// The TV's window: LG's SDL2 fork creates a fullscreen Wayland surface through the webOS
// compositor and registers the app with the system app manager, on every webOS release.
#pragma once
#include <SDL2/SDL.h>
#include <functional>
#include <string>

namespace rnwebos {

struct PointerEvent {
  enum class Kind { Move, Down, Up, Wheel } kind;
  float x, y;   // window pixels
  float wheel;  // Wheel: + = towards the user (scroll down)
};

struct RemoteKey {
  uint32_t webosCode;  // LG key code (e.g. 13 OK, 461 BACK, 37..40 arrows) — see docs/input.md
  int32_t sym;         // SDL keysym as LG's fork reports it
  bool pressed;
  bool repeat;
};

class SDLWindow {
 public:
  bool create(const char* title);
  void destroy();
  // Pumps events; waits up to timeoutMs when idle. Returns false when the app should quit.
  bool pump(int timeoutMs, const std::function<void(const RemoteKey&)>& onKey,
            const std::function<void(const PointerEvent&)>& onPointer = nullptr,
            const std::function<void(const std::string&)>& onText = nullptr);
  // The TV's on-screen keyboard (LG's SDL fork drives it through its Wayland text_model client).
  void showKeyboard(bool show);
  // Video plane: the compositor treats the UI surface as opaque unless its opaque region is
  // cleared; call before each swap while video is on screen (Wayland set_opaque_region(NULL)).
  void clearOpaqueRegion();
  void swap();
  int width() const { return width_; }
  int height() const { return height_; }

 private:
  SDL_Window* window_{nullptr};
  SDL_GLContext gl_{nullptr};
  void* wlSurface_{nullptr};
  bool keyboardWanted_{false}; // shown again when the window gains focus (it rises only with focus)
  void grabWaylandSurface();
  int width_{1920}, height_{1080};
};

} // namespace rnwebos
