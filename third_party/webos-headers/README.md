Headers matching the ABI the TVs actually run, kept ahead of the NDK sysroot's newer copies:

- `SDL2/` — SDL 2.0.4 headers (zlib licence). LG ships a fork of SDL 2.0.x on every webOS release;
  compiling against 2.0.4 keeps us to the API that exists everywhere. Newer `SDL_webOS*` entry points
  are resolved with `dlsym` at runtime.
- `GLES2/`, `KHR/` — Khronos OpenGL ES 2.0 headers (MIT-style licence).
