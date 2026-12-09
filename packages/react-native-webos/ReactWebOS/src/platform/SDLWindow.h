// The TV's window: LG's SDL2 fork creates a fullscreen Wayland surface through the webOS
// compositor and registers the app with the system app manager, on every webOS release.
#pragma once
#include "TextModel.h"
#include <SDL2/SDL.h>
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace rnwebos {

struct PointerEvent {
  enum class Kind { Move, Down, Up, Wheel } kind;
  float x, y;   // window pixels
  float wheel;  // Wheel: + = towards the user (scroll down)
};

struct RemoteKey {
  uint32_t webosCode;  // the SDL scancode LG's SDL reports (BACK 482, Play 450...), or with webCode a web key code
  int32_t sym;         // SDL keysym as LG's fork reports it (0 for the TV's own keys)
  bool pressed;
  bool repeat;
  bool shift = false, ctrl = false; // keyboard modifiers (a USB keyboard; injected keys)
  bool webCode = false;             // webosCode is already a web key code (the dev key FIFO)
};

// A key as the web key code webOS web apps get for it (37-40 arrows, 13 OK, 461 BACK, 415 Play,
// 19 Pause, 413 Stop, 412 Rewind, 417 Fast-forward, 179 Play/Pause, 403-406 colours, 427/428
// channel, 457 Info, 8 backspace, 36/35 Home/End, 46 Delete, letters 65-90, digits 48-57), or
// 0 for keys the app doesn't get. Measured with Beanjar's IR remote on webOS 6.
uint32_t webKeyCode(const RemoteKey& k);

class SDLWindow {
 public:
  bool create(const char* title);
  void destroy();
  // Pumps events; waits up to timeoutMs when idle. Returns false when the app should quit.
  bool pump(int timeoutMs, const std::function<void(const RemoteKey&)>& onKey,
            const std::function<void(const PointerEvent&)>& onPointer = nullptr,
            const std::function<void(const std::string&)>& onText = nullptr);
  // The TV's on-screen keyboard: our own text_model client (TextModel.h); LG's SDL's where the TV
  // lacks what it needs.
  void showKeyboard(bool show);
  // the TV closed the keyboard panel on its own (not through showKeyboard(false))
  void setKeyboardClosedHandler(std::function<void()> h) { onKeyboardClosed_ = std::move(h); }
  // The panel's visibility as RN's Keyboard events: WillShow when it is asked for, DidShow when the
  // TV reports it up, WillHide + DidHide when it goes (hidden by the app or closed by the TV).
  enum class KeyboardEvent { WillShow, DidShow, WillHide, DidHide };
  void setKeyboardEventHandler(std::function<void(KeyboardEvent)> h) { onKeyboardEvent_ = std::move(h); }
  // The app's lifecycle as SDL reports it (measured on the webOS 6 VM, as on the C1): another app
  // or Home -> minimized + WILL/DIDENTERBACKGROUND + focus lost; back -> restored +
  // WILL/DIDENTERFOREGROUND + focus gained (also once after the first frame); an overlay such as
  // Settings -> focus lost only. The process keeps running in the background.
  enum class Lifecycle { Background, Foreground, Blur, Focus };
  void setLifecycleHandler(std::function<void(Lifecycle)> h) { onLifecycle_ = std::move(h); }
  // From any thread: bring the window to the front at the next pump (a relaunch)
  static void requestRaise();
  // The Magic Remote's pointer: hide it, as the TV does when an arrow key is pressed (it comes back
  // when the remote moves). LG's SDL_webOSCursorVisibility, from webOS 3; a no-op before it.
  static void hideCursor();
  // Video plane: the compositor treats the UI surface as opaque unless its opaque region is
  // cleared; call before each swap while video is on screen (Wayland set_opaque_region(NULL)).
  void clearOpaqueRegion();
  // Present. damage: the rects (GL coordinates: x, y from the bottom-left, w, h) that changed since
  // the last frame, when the driver can be told (EGL swap with damage); empty: all of it.
  void swap(const std::vector<std::array<int, 4>>& damage = {});
  // How many frames old the back buffer's content is (EGL_EXT_buffer_age): 0 = unknown, redraw all.
  int bufferAge();
  // Keep the window's content across swaps (EGL_BUFFER_PRESERVED) or not; true if the driver took it.
  bool preserveContent(bool on);
  int width() const { return width_; }
  int height() const { return height_; }

 private:
  SDL_Window* window_{nullptr};
  SDL_GLContext gl_{nullptr};
  void* wlSurface_{nullptr};
  void* wlDisplay_{nullptr};
  TextModel textModel_;
  // the pump's handlers, for the text model's events (dispatched inside pump())
  const std::function<void(const RemoteKey&)>* pumpKey_{nullptr};
  const std::function<void(const std::string&)>* pumpText_{nullptr};
  void panelKey(uint32_t webCode, bool pressed);
  void applyKeyboard();
  Uint32 createdAt_{0};        // SDL_GetTicks() when the window was made
  bool keyboardWanted_{false}; // asked for by showKeyboard()
  bool keyboardShown_{false};  // SDL_StartTextInput in effect
  bool keyboardWaiting_{false}; // wanted, but the window has no keyboard focus yet
  bool keyboardSeenUp_{false};  // SDL_IsScreenKeyboardShown reported it up since the last show
  Uint32 keyboardShownAt_{0}, keyboardCheckedAt_{0};
  std::function<void()> onKeyboardClosed_;
  std::function<void(KeyboardEvent)> onKeyboardEvent_;
  void keyboardEvent(KeyboardEvent e) { if (onKeyboardEvent_) onKeyboardEvent_(e); }
  std::function<void(Lifecycle)> onLifecycle_;
  void grabWaylandSurface();
  void initEgl();
  struct Egl { // EGL types as void*/int: EGLDisplay/EGLSurface are pointers, EGLint/EGLBoolean 32-bit
    void* display = nullptr;
    void* surface = nullptr;
    bool bufferAge = false;
    unsigned (*surfaceAttrib)(void*, void*, int, int) = nullptr;
    unsigned (*querySurface)(void*, void*, int, int*) = nullptr;
    unsigned (*swapWithDamage)(void*, void*, const int*, int) = nullptr;
  } egl_;
  int width_{1920}, height_{1080};
};

} // namespace rnwebos
