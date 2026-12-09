#include "SDLWindow.h"
#include "TextModel.h"
#include <GLES2/gl2.h>
#include <dlfcn.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <SDL2/SDL_syswm.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <cstring>

namespace rnwebos {

namespace {
uint32_t g_raiseEvent = 0; // SDLWindow::requestRaise's event type
}

bool SDLWindow::create(const char* title) {
  // The TV's screensaver (130 s on a C1) may start: an app left on a still screen must not keep an
  // OLED panel lit. With this hint "0", LG's SDL resets the TV's screensaver timer for the app's
  // whole life; it is held off only on request instead (keepAwake.js: a playing <Video>, KeepAwake).
  SDL_SetHint("SDL_VIDEO_ALLOW_SCREENSAVER", "1");
  // Without this the TV may keep the remote's BACK key for itself (webosbrew samples); EXIT is
  // left to the system, which closes the app as webOS users expect. Must precede video init.
  SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_BACK", "true");
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    std::fprintf(stderr, "[sdl] SDL_Init failed: %s\n", SDL_GetError());
    return false;
  }
  const char* driver = SDL_GetCurrentVideoDriver();
  SDL_version v;
  SDL_GetVersion(&v);
  std::printf("[sdl] SDL %d.%d.%d, video driver %s\n", v.major, v.minor, v.patch, driver ? driver : "?");
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
  SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
  SDL_GL_SetAttribute(SDL_GL_BUFFER_SIZE, 32);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8); // rounded / transformed clipping
  // The UI is always 1920x1080; the compositor scales to the panel (never render at 4K).
  window_ = SDL_CreateWindow(title, 0, 0, 1920, 1080, SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN);
  createdAt_ = SDL_GetTicks();
  if (!g_raiseEvent) g_raiseEvent = SDL_RegisterEvents(1);
  if (!window_) {
    std::fprintf(stderr, "[sdl] CreateWindow failed: %s\n", SDL_GetError());
    return false;
  }
  gl_ = SDL_GL_CreateContext(window_);
  if (!gl_) {
    std::fprintf(stderr, "[sdl] GL context failed: %s\n", SDL_GetError());
    return false;
  }
  SDL_GL_SetSwapInterval(1);
  // SDL_GL_GetDrawableSize appeared in SDL 2.0.1; webOS 1 ships LG's SDL 2.0.0. Resolve it at
  // runtime (a direct call is a lazily-bound symbol that kills the process there).
  using DrawableSizeFn = void (*)(SDL_Window*, int*, int*);
  if (auto fn = reinterpret_cast<DrawableSizeFn>(dlsym(RTLD_DEFAULT, "SDL_GL_GetDrawableSize"))) fn(window_, &width_, &height_);
  if (width_ <= 0 || height_ <= 0) SDL_GetWindowSize(window_, &width_, &height_);
  GLint alphaBits = -1;
  glGetIntegerv(GL_ALPHA_BITS, &alphaBits);
  std::printf("[gl] %s / %s, drawable %dx%d, alpha bits %d\n", (const char*)glGetString(GL_RENDERER),
              (const char*)glGetString(GL_VERSION), width_, height_, alphaBits);
  grabWaylandSurface();
  initEgl();
  textModel_.onCommit = [this](const std::string& text) {
    if (pumpText_ && *pumpText_) (*pumpText_)(text);
  };
  textModel_.onKeysym = [this](uint32_t sym, bool pressed) {
    uint32_t code = 0;
    switch (sym) { // X keysyms -> web key codes
      case 0xff08: code = 8; break;                 // BackSpace
      case 0xff0d: case 0xff8d: code = 13; break;   // Return, KP_Enter
      case 0xff51: code = 37; break;                // Left
      case 0xff52: code = 38; break;                // Up
      case 0xff53: code = 39; break;                // Right
      case 0xff54: code = 40; break;                // Down
      case 0xff50: code = 36; break;                // Home
      case 0xff57: code = 35; break;                // End
      case 0xffff: code = 46; break;                // Delete
      default: std::printf("[keyboard] panel keysym 0x%x not mapped\n", sym); return;
    }
    panelKey(code, pressed);
  };
  textModel_.onDeleteSurrounding = [this](int index, uint32_t length) {
    // relative to the caret: before it as Backspaces, after it as Deletes
    const uint32_t code = index < 0 ? 8 : 46;
    for (uint32_t i = 0; i < length; ++i) { panelKey(code, true); panelKey(code, false); }
  };
  textModel_.onPanel = [this](bool up) {
    if (up) {
      if (keyboardShown_) keyboardEvent(KeyboardEvent::DidShow);
      return;
    }
    if (!keyboardShown_ || !keyboardWanted_) return;
    // the TV closed it (its own close key, BACK on the panel): the edit ends as with BACK
    std::printf("[keyboard] closed by the TV\n");
    textModel_.hide();
    keyboardShown_ = keyboardWanted_ = false;
    keyboardEvent(KeyboardEvent::WillHide);
    keyboardEvent(KeyboardEvent::DidHide);
    if (onKeyboardClosed_) onKeyboardClosed_();
  };
  if (!getenv("RNW_SDL_KEYBOARD")) textModel_.init(wlDisplay_, wlSurface_);
  return true;
}

// EGL, found at runtime (SDL loaded libEGL): buffer age and swap with damage, for partial redraw.
void SDLWindow::initEgl() {
  auto sym = [](const char* n) { return dlsym(RTLD_DEFAULT, n); };
  auto getDisplay = reinterpret_cast<EGLDisplay (*)()>(sym("eglGetCurrentDisplay"));
  auto getSurface = reinterpret_cast<EGLSurface (*)(EGLint)>(sym("eglGetCurrentSurface"));
  auto queryString = reinterpret_cast<const char* (*)(EGLDisplay, EGLint)>(sym("eglQueryString"));
  auto getProc = reinterpret_cast<void* (*)(const char*)>(sym("eglGetProcAddress"));
  egl_.querySurface = reinterpret_cast<decltype(egl_.querySurface)>(sym("eglQuerySurface"));
  if (!getDisplay || !getSurface || !queryString || !egl_.querySurface) {
    std::printf("[egl] not found: full redraws\n");
    return;
  }
  egl_.display = getDisplay();
  egl_.surface = getSurface(EGL_DRAW);
  const char* ext = queryString(egl_.display, EGL_EXTENSIONS);
  std::string e = ext ? ext : "";
  auto has = [&](const char* n) { return (" " + e + " ").find(std::string(" ") + n + " ") != std::string::npos; };
  egl_.bufferAge = has("EGL_EXT_buffer_age");
  if (getProc) {
    if (has("EGL_KHR_swap_buffers_with_damage"))
      egl_.swapWithDamage = reinterpret_cast<decltype(egl_.swapWithDamage)>(getProc("eglSwapBuffersWithDamageKHR"));
    else if (has("EGL_EXT_swap_buffers_with_damage"))
      egl_.swapWithDamage = reinterpret_cast<decltype(egl_.swapWithDamage)>(getProc("eglSwapBuffersWithDamageEXT"));
  }
  egl_.surfaceAttrib = reinterpret_cast<decltype(egl_.surfaceAttrib)>(sym("eglSurfaceAttrib"));
  std::printf("[egl] buffer age %s, swap with damage %s\n[egl] %s\n", egl_.bufferAge ? "yes" : "no",
              egl_.swapWithDamage ? "yes" : "no", e.c_str());
}

bool SDLWindow::preserveContent(bool on) {
  if (!egl_.surfaceAttrib) return false;
  int sb = 0;
  egl_.surfaceAttrib(egl_.display, egl_.surface, EGL_SWAP_BEHAVIOR, on ? EGL_BUFFER_PRESERVED : EGL_BUFFER_DESTROYED);
  egl_.querySurface(egl_.display, egl_.surface, EGL_SWAP_BEHAVIOR, &sb);
  bool ok = sb == (on ? EGL_BUFFER_PRESERVED : EGL_BUFFER_DESTROYED);
  std::printf("[egl] preserved swaps %s: %s\n", on ? "on" : "off", ok ? "ok" : "refused");
  return ok;
}

int SDLWindow::bufferAge() {
  if (!egl_.bufferAge) return 0;
  int age = 0;
  if (!egl_.querySurface(egl_.display, egl_.surface, EGL_BUFFER_AGE_EXT, &age)) return 0;
  return age;
}

// SDL_SysWMinfo (32-bit): version u8[3]@0, subsystem int@4, union@8 {wl_display*, wl_surface*}.
// LG's fork writes a larger struct than the 2.0.4 headers declare, so over-allocate; and the
// version must be the library's own (from 2.0.6 SDL rejects a mismatched one silently).
void SDLWindow::grabWaylandSurface() {
  alignas(8) unsigned char info[512] = {0};
  SDL_GetVersion(reinterpret_cast<SDL_version*>(info));
  int ok = SDL_GetWindowWMInfo(window_, reinterpret_cast<SDL_SysWMinfo*>(info));
  int subsystem;
  std::memcpy(&subsystem, info + 4, sizeof subsystem);
  if (ok && subsystem == 6 /* SDL_SYSWM_WAYLAND */) {
    std::memcpy(&wlDisplay_, info + 8, sizeof(void*));
    std::memcpy(&wlSurface_, info + 8 + sizeof(void*), sizeof(void*));
  }
  std::printf("[sdl] wm subsystem=%d wl_surface=%p\n", subsystem, wlSurface_);
}

void SDLWindow::clearOpaqueRegion() {
  using MarshalFn = void (*)(void*, uint32_t, ...);
  static auto marshal = reinterpret_cast<MarshalFn>(dlsym(RTLD_DEFAULT, "wl_proxy_marshal"));
  // wl_surface opcode 4 = set_opaque_region; the commit comes with the next swap
  if (wlSurface_ && marshal) marshal(wlSurface_, 4, static_cast<void*>(nullptr));
}

void SDLWindow::destroy() {
  if (gl_) SDL_GL_DeleteContext(gl_);
  if (window_) SDL_DestroyWindow(window_);
  SDL_Quit();
}

// Only records the wish: applyKeyboard() (end of each pump) shows or hides the panel. LG's
// WebOSShowScreenKeyboard crashed in wl_proxy_marshal_constructor on a hide + show in a row (and
// on a show again after one made without focus), so calls are coalesced per pump, a show is never
// repeated, and the panel is only asked for once the window holds keyboard focus (without it, SDL
// enables text events and silently skips the panel).
void SDLWindow::showKeyboard(bool show) {
  keyboardWanted_ = show;
}

void SDLWindow::applyKeyboard() {
  if (textModel_.ready()) { // our own client: no start-up delay, the panel reports its state
    if (keyboardWanted_ == keyboardShown_) return;
    if (!keyboardWanted_) {
      textModel_.hide();
      keyboardShown_ = false;
      std::printf("[keyboard] hide\n");
      keyboardEvent(KeyboardEvent::WillHide);
      keyboardEvent(KeyboardEvent::DidHide);
      return;
    }
    if (!(SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS)) { // the panel needs the window focused
      if (!keyboardWaiting_) {
        keyboardWaiting_ = true;
        std::printf("[keyboard] waiting for window focus\n");
        SDL_RaiseWindow(window_);
      }
      return;
    }
    keyboardWaiting_ = false;
    std::printf("[keyboard] show (text_model)\n");
    textModel_.show();
    keyboardShown_ = true;
    keyboardEvent(KeyboardEvent::WillShow);
    return;
  }
  if (keyboardWanted_ && keyboardShown_) {
    // The TV may close the panel itself: tell the app (once), which ends the edit as BACK would.
    Uint32 now = SDL_GetTicks();
    if (now - keyboardCheckedAt_ < 250) return;
    keyboardCheckedAt_ = now;
    bool up = SDL_IsScreenKeyboardShown(window_);
    if (up) {
      if (!keyboardSeenUp_) keyboardEvent(KeyboardEvent::DidShow);
      keyboardSeenUp_ = true;
      return;
    }
    if (!keyboardSeenUp_ && now - keyboardShownAt_ < 3000) return; // still rising
    std::printf("[keyboard] closed by the TV\n");
    SDL_StopTextInput();
    keyboardShown_ = keyboardWanted_ = false;
    keyboardEvent(KeyboardEvent::WillHide);
    keyboardEvent(KeyboardEvent::DidHide);
    if (onKeyboardClosed_) onKeyboardClosed_();
    return;
  }
  if (keyboardWanted_ == keyboardShown_) return;
  if (!keyboardWanted_) {
    SDL_StopTextInput();
    keyboardShown_ = false;
    std::printf("[keyboard] hide\n");
    keyboardEvent(KeyboardEvent::WillHide);
    keyboardEvent(KeyboardEvent::DidHide);
    return;
  }
  // Not in the window's first seconds either: a show right after launch (an autoFocus input, a
  // prompt) crashed in WebOSShowScreenKeyboard, whose text-model factory isn't valid yet then
  // (wl_proxy_marshal_constructor+0x5, webOS 6.5; 2 of ~10 launches).
  if (SDL_GetTicks() - createdAt_ < 2000) return;
  Uint32 flags = SDL_GetWindowFlags(window_);
  if (!(flags & SDL_WINDOW_INPUT_FOCUS)) { // asked again on every pump until focus comes
    if (!keyboardWaiting_) {
      keyboardWaiting_ = true;
      std::printf("[keyboard] waiting for window focus\n");
      SDL_RaiseWindow(window_);
    }
    return;
  }
  keyboardWaiting_ = false;
  std::printf("[keyboard] show (support=%d)\n", int(SDL_HasScreenKeyboardSupport()));
  SDL_StartTextInput();
  keyboardShown_ = true;
  keyboardSeenUp_ = false;
  keyboardShownAt_ = keyboardCheckedAt_ = SDL_GetTicks();
  keyboardEvent(KeyboardEvent::WillShow);
}

uint32_t webKeyCode(const RemoteKey& k) {
  if (k.webCode) return k.webosCode;
  // the TV's own keys (LG's SDL scancodes; their keysym is 0)
  switch (k.webosCode) {
    case 482: return 461;                         // BACK
    case 450: return 415;                         // Play
    case 72: return 19;                           // Pause (SDL_SCANCODE_PAUSE)
    case 120: case 260: return 413;               // Stop (SDL_SCANCODE_STOP, AUDIOSTOP)
    case 452: return 412;                         // Rewind
    case 451: return 417;                         // Fast-forward
    case 261: return 179;                         // Play/Pause (AUDIOPLAY)
    case 258: return 176;                         // Next (AUDIONEXT)
    case 259: return 177;                         // Previous (AUDIOPREV)
    case 486: case 487: case 488: case 489: return 403 + (k.webosCode - 486); // red, green, yellow, blue
    case 480: return 427;                         // Channel up
    case 481: return 428;                         // Channel down
    case 499: return 457;                         // Info
    default: break;
  }
  // keysyms: the remote's arrows and OK, keyboards
  switch (k.sym) {
    case SDLK_LEFT: return 37;
    case SDLK_UP: return 38;
    case SDLK_RIGHT: return 39;
    case SDLK_DOWN: return 40;
    case SDLK_RETURN: case SDLK_KP_ENTER: return 13;
    case SDLK_ESCAPE: case SDLK_AC_BACK: return 461;
    case SDLK_BACKSPACE: return 8;
    case SDLK_HOME: return 36;
    case SDLK_END: return 35;
    case SDLK_DELETE: return 46;
    case SDLK_AUDIOPLAY: return 179;
    case SDLK_AUDIOSTOP: return 413;
    default: break;
  }
  if (k.sym >= SDLK_a && k.sym <= SDLK_z) return uint32_t(65 + (k.sym - SDLK_a));
  if (k.sym >= SDLK_0 && k.sym <= SDLK_9) return uint32_t(48 + (k.sym - SDLK_0));
  return 0;
}

void SDLWindow::hideCursor() {
  using Fn = SDL_bool (*)(SDL_bool);
  static auto fn = reinterpret_cast<Fn>(dlsym(RTLD_DEFAULT, "SDL_webOSCursorVisibility"));
  // its return value isn't a result (LG's SDL on webOS 6 doesn't set it): it asks the compositor
  if (fn) fn(SDL_FALSE);
  std::printf("[pointer] hide%s\n", fn ? "" : ": not in this SDL");
}

void SDLWindow::requestRaise() {
  if (!g_raiseEvent) return;
  SDL_Event e{};
  e.type = g_raiseEvent;
  SDL_PushEvent(&e);
}

bool SDLWindow::pump(int timeoutMs, const std::function<void(const RemoteKey&)>& onKey,
                     const std::function<void(const PointerEvent&)>& onPointer,
                     const std::function<void(const std::string&)>& onText) {
  SDL_Event e;
  bool have;
  if (timeoutMs > 0 && timeoutMs < 8) {
    // a short wait (an animation frame due): polled in 1 ms sleeps, as SDL's timed wait can wake
    // several ms late, which cost JS animation frames
    const Uint64 end = SDL_GetPerformanceCounter() + SDL_GetPerformanceFrequency() * Uint64(timeoutMs) / 1000;
    while (!(have = SDL_PollEvent(&e)) && SDL_GetPerformanceCounter() < end)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
  } else {
    have = timeoutMs > 0 ? SDL_WaitEventTimeout(&e, timeoutMs) : SDL_PollEvent(&e);
  }
  while (have) {
    switch (e.type) {
      case SDL_QUIT:
        return false;
      case SDL_KEYDOWN:
      case SDL_KEYUP: {
        // LG's SDL fork lays SDL_KeyboardEvent out differently from upstream: read the raw bytes
        // (offsets established by Native Jelly on webOS 3.x .. 26).
        const auto* raw = reinterpret_cast<const uint8_t*>(&e);
        uint32_t state, code, sym;
        std::memcpy(&state, raw + 16, 4);
        std::memcpy(&code, raw + 20, 4);
        std::memcpy(&sym, raw + 24, 4);
        RemoteKey k{code, int32_t(sym), (state & 0xff) == 1, (state & 0x100) != 0};
        SDL_Keymod mod = SDL_GetModState();
        k.shift = (mod & KMOD_SHIFT) != 0;
        k.ctrl = (mod & KMOD_CTRL) != 0;
        if (e.type == SDL_KEYUP) k.pressed = false;
        if (onKey) onKey(k);
        break;
      }
      case SDL_TEXTINPUT: {
        // LG's fork inserts `Uint32 inputSource` before text[] (text at +16, not stock +12).
        // inputSource is a small integer, so a printable byte at +12 means a stock layout.
        const auto* raw = reinterpret_cast<const char*>(&e);
        const char* text = static_cast<unsigned char>(raw[12]) >= 0x20 ? raw + 12 : raw + 16;
        std::string s(text, strnlen(text, 32));
        if (!s.empty() && onText) onText(s);
        break;
      }
      case SDL_MOUSEMOTION:
        if (onPointer) onPointer({PointerEvent::Kind::Move, float(e.motion.x), float(e.motion.y), 0});
        break;
      case SDL_MOUSEBUTTONDOWN:
      case SDL_MOUSEBUTTONUP:
        if (onPointer && e.button.button == SDL_BUTTON_LEFT)
          onPointer({e.type == SDL_MOUSEBUTTONDOWN ? PointerEvent::Kind::Down : PointerEvent::Kind::Up,
                     float(e.button.x), float(e.button.y), 0});
        break;
      case SDL_MOUSEWHEEL: {
        int mx = 0, my = 0;
        SDL_GetMouseState(&mx, &my);
        if (onPointer) onPointer({PointerEvent::Kind::Wheel, float(mx), float(my), float(-e.wheel.y)});
        break;
      }
      case SDL_APP_DIDENTERBACKGROUND:
        if (onLifecycle_) onLifecycle_(Lifecycle::Background);
        break;
      case SDL_APP_DIDENTERFOREGROUND:
        if (onLifecycle_) onLifecycle_(Lifecycle::Foreground);
        break;
      case SDL_WINDOWEVENT:
        if (onLifecycle_ && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) onLifecycle_(Lifecycle::Blur);
        if (onLifecycle_ && e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) onLifecycle_(Lifecycle::Focus);
        break;
      default:
        if (g_raiseEvent && e.type == g_raiseEvent && window_) {
          std::printf("[lifecycle] raising the window\n");
          SDL_RestoreWindow(window_);
          SDL_RaiseWindow(window_);
        }
        break;
    }
    have = SDL_PollEvent(&e);
  }
  // the text model's events (SDL's pump above read them from the display's socket)
  pumpKey_ = &onKey;
  pumpText_ = &onText;
  textModel_.dispatch();
  pumpKey_ = nullptr;
  pumpText_ = nullptr;
  applyKeyboard();
  return true;
}

// a key of the panel's, as the remote's keys reach the app (a web key code)
void SDLWindow::panelKey(uint32_t webCode, bool pressed) {
  if (!pumpKey_ || !*pumpKey_) return;
  RemoteKey k{webCode, 0, pressed, false};
  k.webCode = true;
  (*pumpKey_)(k);
}

void SDLWindow::swap(const std::vector<std::array<int, 4>>& damage) {
  // GL coordinates: rects are x, y from the bottom-left, w, h
  if (egl_.swapWithDamage && !damage.empty()) {
    std::vector<int> r;
    for (const auto& d : damage) r.insert(r.end(), {d[0], d[1], d[2], d[3]});
    if (egl_.swapWithDamage(egl_.display, egl_.surface, r.data(), int(damage.size()))) return;
  }
  SDL_GL_SwapWindow(window_);
}

} // namespace rnwebos
