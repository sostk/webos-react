#include "SDLWindow.h"
#include <GLES2/gl2.h>
#include <cstdio>
#include <cstring>

namespace rnwebos {

bool SDLWindow::create(const char* title) {
  SDL_SetHint("SDL_VIDEO_ALLOW_SCREENSAVER", "0");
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
  SDL_GL_GetDrawableSize(window_, &width_, &height_);
  if (width_ <= 0 || height_ <= 0) SDL_GetWindowSize(window_, &width_, &height_);
  std::printf("[gl] %s / %s, drawable %dx%d\n", (const char*)glGetString(GL_RENDERER),
              (const char*)glGetString(GL_VERSION), width_, height_);
  return true;
}

void SDLWindow::destroy() {
  if (gl_) SDL_GL_DeleteContext(gl_);
  if (window_) SDL_DestroyWindow(window_);
  SDL_Quit();
}

bool SDLWindow::pump(int timeoutMs, const std::function<void(const RemoteKey&)>& onKey,
                     const std::function<void(const PointerEvent&)>& onPointer) {
  SDL_Event e;
  bool have = timeoutMs > 0 ? SDL_WaitEventTimeout(&e, timeoutMs) : SDL_PollEvent(&e);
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
        if (e.type == SDL_KEYUP) k.pressed = false;
        if (onKey) onKey(k);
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
      default:
        break;
    }
    have = SDL_PollEvent(&e);
  }
  return true;
}

void SDLWindow::swap() { SDL_GL_SwapWindow(window_); }

} // namespace rnwebos
