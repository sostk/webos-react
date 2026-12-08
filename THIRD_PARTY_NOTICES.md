# Third-party notices

react-native-webos is MIT-licensed (see [LICENSE](LICENSE)). The native runtime (`rnwebos`) and
the prebuilt native modules shipped in the `react-native-webos-core` npm package contain code from the
projects below, each under its own license. Their full license texts are in their source
distributions, at the versions listed (`scripts/fetch-deps.sh` fetches exactly these).

## Linked into the runtime (`runtime/rnwebos`, `runtime/rnwebos-release`)

| Component | Version | License |
|---|---|---|
| [React Native](https://github.com/facebook/react-native) (ReactCommon C++: Fabric, Yoga, TurboModules, ReactCxxPlatform) | 0.88.1 | MIT |
| [Hermes](https://github.com/facebook/hermes) (Hermes V1, incl. its `llvh` support library) | as pinned by React Native 0.88.1 | MIT (`llvh`: Apache-2.0 with LLVM exception) |
| [Folly](https://github.com/facebook/folly) | 2024.11.18.00 | Apache-2.0 |
| [Boost](https://www.boost.org) (headers) | 1.83.0 | BSL-1.0 |
| [{fmt}](https://github.com/fmtlib/fmt) | 12.1.0 | MIT |
| [glog](https://github.com/google/glog) | 0.3.5 | BSD-3-Clause |
| [gflags](https://github.com/gflags/gflags) | 2.2.0 | BSD-3-Clause |
| [double-conversion](https://github.com/google/double-conversion) | 1.1.6 | BSD-3-Clause |
| [fast_float](https://github.com/fastfloat/fast_float) | 8.0.0 | MIT / Apache-2.0 / BSL-1.0 |
| [JSON for Modern C++](https://github.com/nlohmann/json) | 3.11.2 | MIT |
| [SheenBidi](https://github.com/Tehreer/SheenBidi) (Unicode bidirectional algorithm) | 67b6f9d | Apache-2.0 |
| [stb_image](https://github.com/nothings/stb) | vendored in `third_party/stb` | MIT / public domain |
| [ICU](https://github.com/unicode-org/icu) (C headers only; the TV's own ICU is used at run time) | 74.2 | Unicode-3.0 |
| [SQLite](https://sqlite.org) (C header only; the TV's own SQLite is used at run time) | 3.53.3 | Public domain |
| [SDL 2.0](https://www.libsdl.org) (headers only, 2.0.4 ABI; the TV's own LG SDL is used) | 2.0.4 | Zlib |
| [Khronos](https://github.com/KhronosGroup) OpenGL ES 2 / KHR headers | vendored in `third_party/webos-headers` | MIT |
| [webosbrew/tv-native-apis](https://github.com/webosbrew/tv-native-apis), [webosbrew/webos-userland](https://github.com/webosbrew/webos-userland) (headers for the TV's own libraries) | pinned in `scripts/fetch-deps.sh` | Unlicense (public domain) |

The C++ standard library (libstdc++, GCC Runtime Library Exception) is linked statically.

## Prebuilt native modules (`prebuilt/`, packaged only into apps that use the library)

| Module | Contains | License |
|---|---|---|
| `react-native-nitro-modules` | [Nitro Modules](https://github.com/mrousavy/nitro) core (0.37.2) | MIT |
| `react-native-mmkv` | [react-native-mmkv](https://github.com/mrousavy/react-native-mmkv) (4.3.2) + [MMKV](https://github.com/Tencent/MMKV) core (2.4.1) | MIT; MMKV BSD-3-Clause |
| `lottie-react-native`, `react-native-svg` | [ThorVG](https://github.com/thorvg/thorvg) (1.1.4) | MIT |

## Used from the TV at run time (not redistributed)

LG's SDL2 fork, EGL/GLES2, Wayland, FreeType, HarfBuzz, libcurl, OpenSSL, libjpeg, glib,
ICU, the NDL media library and the Luna service bus are the TV's own libraries, loaded
from its firmware.
