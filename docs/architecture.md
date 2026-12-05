# React Native for LG webOS — analysis and architecture

Goal: run React Native apps on LG webOS TVs as **native** apps (`"type": "native"` IPK, an ELF
binary drawing with GLES through the TV's compositor), not as web apps in the TV browser. Target:
every webOS TV release that is practical. Test on Beanjar VMs (webOS 1–26) and on a real webOS 6.5 TV.

## 1. What existing native webOS projects teach us

| Project | Stack | Lessons for us |
|---|---|---|
| **Native Jelly / PlxNative** (local: `~/beanjar-lab/native-jelly`) | C + Rust, SDL2 + GLES2, webosbrew buildroot NDK, Starfish/ACB video | Link only libraries whose **SONAME is stable across webOS releases** (SDL2, GLESv2, EGL, wayland-client, glib, luna-service2). `dlopen` anything whose SONAME moves (curl `.so.5`→`.so.4`, FFmpeg, libAcbAPI deleted at 5.0). Otherwise the loader kills the process at `exec()` with no log. Check the binary offline against 14 firmware symbol inventories (`tools/fwcompat.py`). LG's **SDL2 is a fork**: `SDL_KeyboardEvent` is shifted, so read the webOS keycode at a raw offset (+20). `SDL_SysWMinfo` is bigger than declared. Some firmwares ship sdl2-compat over SDL3. Render at the **drawable** size (1080p), never the panel's 4K. The TV keyboard comes up through `SDL_StartTextInput`. Use `-mcpu`-safe codegen: ARMv6 barriers SIGILL on A53. |
| **Moonlight TV** (mariotaku) | C, SDL2, LVGL UI, `ss4s` media abstraction with per-webOS backends (NDL / DILE / SMP) loaded at runtime | One binary covering many webOS versions by **picking the platform API at runtime**. The UI toolkit (LVGL) sits on SDL2 + GLES. The same pattern fits our video component. |
| **Kodi for webOS** (21 "Omega"+) | C++, Wayland + EGL, Starfish media pipeline; webOS 4+ (not K5LP) | A large C++ app is viable. Hardware decode needs LG's media APIs, not the open SDK alone. |
| **Flutter for webOS** (LG official, webOS 26 Re:New+; plus the local experiment in `~/beanjar-lab/home/flutter`) | Flutter engine embedder on Wayland/EGL | The official SDK only targets webOS 26. The local "compat" build, which bundles glibc, libstdc++ and a Wayland shim, ran tests on webOS 5, 6, 22, 23, 24, 25 and 26. It **produced no output on webOS 4/4.5**. DRM failed everywhere. Lesson: a modern C++ framework runtime works across releases if we **bring our own C++ runtime** and avoid a hard dependency on a particular `wl_webos_shell` version. That shell protocol changes opcodes between releases, per the webosbrew Wayland guide. |
| **Sony react-native-skia** | RN (Fabric) + Skia on embedded Linux TVs | Proof that RN's C++ core plus a custom renderer works on TV-class Linux. |
| **RN `ReactCxxPlatform` + Fantom** (upstream, `third_party/react-native`) | Pure C++ RN host used by Meta's test runner on desktop Linux | **This is the base.** `ReactHost` already wires Hermes, Fabric (`Scheduler`), TurboModules, timers, Metro/dev server, LogBox, networking and WebSocket modules. A platform provides an `IMountingManager` (render the mounted tree), `IHttpClient`, `IWebSocketClient`, `IImageLoader`, a `TextLayoutManager`, and an event loop. |

## 2. Hard constraints found on this machine and TV

- TV: webOS 6.5.3 ("kisscurl"), aarch64 kernel with an **armv7 softfp 32-bit userland**, glibc 2.28,
  libstdc++ from GCC 8, SDL2 2.0.10 (LG fork), about 490 MB free of 2.6 GB RAM.
- NDK (`~/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot`): GCC 16.2, glibc **2.12** sysroot,
  cortex-a9 / NEON / softfp. A C++20 test binary built with `-static-libstdc++ -static-libgcc`
  imports only `GLIBC_2.4` symbols and ran on the TV. **Every C++ dependency is linked statically.**
- The sysroot's OpenSSL 3 and curl are newer than older TVs carry, so link them statically (or dlopen).
- No HarfBuzz in the sysroot; FreeType, libpng, libjpeg-turbo and zlib are present.

## 3. Architecture

```
 JS bundle (Metro, Hermes bytecode via hermesc)      ← standard RN app + `react-native-webos` package
 ─────────────────────────────────────────────────
 Hermes VM (armv7, HEAP_HV_PREFER32, unicode-lite)
 ReactCommon: JSI, Fabric renderer, Yoga, RuntimeScheduler, TurboModules   (upstream, unmodified)
 ReactCxxPlatform: ReactHost, timers, dev support, networking modules      (upstream, unmodified)
 ─────────────────────────────────────────────────
 packages/react-native-webos/ReactWebOS (this repo — the webOS platform layer)
   platform/  SDL2 window + EGL/GLES2 context, main run loop, lifecycle (relaunch, background)
   render/    WebOSMountingManager: ShadowViewMutation → retained view tree → GLES2 painter
              (rounded rects/borders via SDF shader, images, text atlas, clipping, opacity, transforms)
   text/      TextLayoutManager: FreeType (+ HarfBuzz static) measure + layout for Yoga
   input/     remote/D-pad → TV focus engine (RN `isTVSelectable`, `hasTVPreferredFocus`, TVEventHandler),
              Magic Remote pointer → touch events, back key → BackHandler
   modules/   webOS TurboModules: Luna service bus (luna-service2), DeviceInfo, AppState, storage…
   io/        HttpClient (static curl+OpenSSL), WebSocket, image loader (png/jpeg)
 ─────────────────────────────────────────────────
 TV: SDL2 (LG fork) · EGL/GLESv2 · wayland-client · luna-service2 · glib   (stable SONAMEs only)
```

Decisions:
0. **`webos` is a React Native platform of its own** (`Platform.OS === 'webos'`), like the
   out-of-tree Windows/macOS platforms: `react-native-webos` registers the Metro platform and
   serves webOS versions of RN's per-platform modules; native modules have webOS names
   (`PlatformConstants`, `WebOSApp`, `WebOSLuna`, `WebOSAlert`); host components that differ
   per platform get webOS ones (`WebOSTextInput`). Upstream patches are tracked in
   `patches/react-native/` and kept minimal.
1. **Bridgeless New Architecture only** (Fabric + TurboModules); RN 0.88's default. The legacy bridge
   is not supported.
2. **Windowing through the TV's own SDL2**, which LG builds against its own compositor, so we never
   speak `wl_webos_shell` directly. Version-specific quirks are handled at runtime, as in Native Jelly.
3. **A custom GLES2 painter instead of Skia** at first. TVs have 1–1.5 GB RAM (about 500 MB free)
   and Mali-400/450-class GPUs on webOS 3–4. Skia requires clang and adds several MB. The painter
   sits behind a small `Canvas` interface so a Skia backend can be added later.
4. **One binary for all releases**: static C++ runtime, a glibc 2.12 baseline, and dlopen for
   unstable SONAMEs. `fwcompat.py`-style checks run in CI against the firmware symbol inventories.
5. **Developer flow mirrors RN**: Metro on the PC, the app fetches the bundle over HTTP in dev mode
   (`DevServerHelper`), and release IPKs embed the Hermes bytecode bundle.

## 4. Roadmap

| Milestone | Content | Status |
|---|---|---|
| M0 toolchain | deps fetch, CMake toolchain, Hermes cross-build | ✅ |
| M1–M3 window + core + paint | SDL2/GLES window, ReactCommon/ReactCxxPlatform, view rendering | ✅ |
| M4 text | FreeType TextLayoutManager, glyph atlas, synthetic weights, HarfBuzz shaping, UAX #9 bidi (SheenBidi) | ✅ |
| M5 TV input | focus engine, Pressable, BackHandler, Magic Remote | ✅ |
| M6 platform | Image, ScrollView/FlatList, fetch, Animated (native driver), Luna, TextInput, Alert | ✅ |
| M7 tooling | `webos` Metro platform, CLI (bundle/package/install/run/dev/log, --release, ares), Fast Refresh | ✅ (ares path unverified) |
| M8 breadth | Beanjar matrix webOS 1→26 (see docs/MATRIX.md), video, perf/memory | in progress |

Next: video playback (per-release media APIs: exported video window on webOS 5+, older paths
per Native Jelly/Moonlight), Unicode bidi, multiline TextInput, Alert.prompt (done), partial redraw
and memory budget, an app template (`init`).
