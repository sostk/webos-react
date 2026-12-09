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
| `lottie-react-native`, `react-native-svg` | [ThorVG](https://github.com/thorvg/thorvg) (1.1.4), with its copy of Google's [libwebp](https://chromium.googlesource.com/webm/libwebp) decoder | MIT; libwebp BSD-3-Clause (below) |

## Used from the TV at run time (not redistributed)

LG's SDL2 fork, EGL/GLES2, Wayland, FreeType, HarfBuzz, libcurl, OpenSSL, libjpeg, glib,
ICU, the NDL media library and the Luna service bus are the TV's own libraries, loaded
from its firmware.

## libwebp's licence

```
Copyright 2012 Google Inc. All Rights Reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in
    the documentation and/or other materials provided with the
    distribution.

  * Neither the name of Google nor the names of its contributors may
    be used to endorse or promote products derived from this software
    without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Additional IP Rights Grant (Patents)
-------------------------------------
"This implementation" means the copyrightable works distributed by
Google as part of the WebP project.

Google hereby grants to you a perpetual, worldwide, non-exclusive,
no-charge, royalty-free, irrevocable (except as stated in this section)
patent license to make, have made, use, offer to sell, sell, import,
transfer, and otherwise run, modify and propagate the contents of this
implementation of WebP, where such license applies only to those patent
claims, both currently owned by Google and acquired in the future,
licensable by Google that are necessarily infringed by this implementation
of WebP. This grant does not include claims that would be infringed only
as a consequence of further modification of this implementation. If you or
your agent or exclusive licensee institute or order or agree to the
institution of patent litigation against any entity (including a cross-claim
or counterclaim in a lawsuit) alleging that this implementation of WebP or
any code incorporated within this implementation of WebP constitutes direct
or contributory patent infringement, or inducement of patent infringement,
then any patent rights granted to you under this License for this
implementation of WebP shall terminate as of the date such litigation is
filed.
```
