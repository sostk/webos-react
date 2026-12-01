# React Native for LG webOS

React Native apps running **natively** on LG webOS TVs: a native IPK (`"type": "native"`) with
Hermes, React Native's own C++ core (Fabric renderer, Yoga, TurboModules) and a GLES2 renderer.
No browser or WebView is involved.

`webos` is a React Native platform of its own: bundles are built with `--platform webos`,
`Platform.OS === 'webos'`, and `*.webos.js` files are picked up. The usual RN APIs work: `View`,
`Text`, `Image`, `ScrollView`, `FlatList`, `Pressable`, `Animated` (native driver), `BackHandler`,
`fetch`, `Platform.isTV`, and Fast Refresh from Metro.

## The `webos` platform

Like other out-of-tree platforms (react-native-windows, -macos), the platform is a package,
[`packages/react-native-webos`](packages/react-native-webos), plus the native runtime:

- **Metro**: `withWebOS(config)` registers the `webos` platform. React Native splits 14 modules per
  platform (`Foo.android.js`/`Foo.ios.js` behind a type-only `Foo.js`), and for `webos` the resolver
  serves `react-native-webos/overrides/<same path>` instead: `Platform` (`OS: 'webos'`),
  `BackHandler`, view config, image, networking... No fork or copy of React Native.
- **Native modules have webOS names and shapes**: `PlatformConstants` (osVersion, firmware, board),
  `WebOSApp` (exitApp), `WebOSLuna` (service bus).
- **Upstream patches** are minimal and tracked in `patches/react-native/` (today: the dev server
  requests `platform=webos`).

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the design and the analysis of other native
webOS projects (Native Jelly/PlxNative, Moonlight, Kodi, Flutter).

## Status

| Area | State |
|---|---|
| Hermes V1 (armv7 softfp), bytecode bundles | ✅ |
| Fabric + Yoga + TurboModules (RN 0.88.1, upstream sources unmodified) | ✅ |
| One binary for every webOS: glibc ≤ 2.12 symbols, static C++ runtime, only stable SONAMEs linked | ✅ |
| Views: background, borders, per-corner radii, opacity, transforms, overflow clipping | ✅ |
| Text: FreeType, LG Smart UI fonts, weights/italic, wrapping, `numberOfLines`, script fallback | ✅ (no complex shaping yet) |
| Remote: D-pad spatial focus, `focusable`/`hasTVPreferredFocus`, onFocus/onBlur/onPress, BACK → `BackHandler` | ✅ |
| ScrollView / FlatList: native scrolling, reveal-on-focus, `onScroll` (virtualisation), `scrollTo` | ✅ |
| Image: http(s)/file, resizeMode, rounded corners, onLoad/onError | ✅ |
| `fetch` / XHR (TV's libcurl + CA store), WebSocket | ✅ |
| `webos` platform: `Platform.OS === 'webos'`, `*.webos.js`, Metro resolver | ✅ |
| Dev loop: Metro, Fast Refresh | ✅ |
| Animated with `useNativeDriver` (RN's C++ animated) | ✅ |
| Magic Remote: hover focus, click, wheel scroll | ✅ |
| Luna service bus from JS (`react-native-webos` `Luna.call/subscribe`) | ✅ |
| TextInput (TV keyboard), Alert, video, complex-script shaping (HarfBuzz), `run-webos` CLI | ⏳ next |

Verified on a real LG TV (webOS 6.5.3, Mali-G51) and on Beanjar VMs (see `docs/MATRIX.md`).

## Layout

```
cmake/            webOS NDK toolchain, glibc-2.12 compat header
runtime/          the native host (C++): platform, renderer, text, focus, modules
  src/platform/   SDL2 window (LG's fork), dev key FIFO
  src/render/     mounting manager, view tree, GLES2 painter, focus engine, images
  src/text/       FontManager (FreeType), paragraph layout, TextLayoutManager
  src/view-platform/  webOS HostPlatformViewProps (TV focus props)
  src/modules/    TurboModules: PlatformConstants, WebOSApp, WebOSLuna
packages/react-native-webos/  JS side of the platform: Metro resolver, overrides, Luna API
patches/react-native/         tracked changes to upstream RN (applied by fetch-deps)
scripts/          fetch-deps, build-hermes, codegen, package-app, mkipk, tv.sh
examples/hello/   TV catalogue sample app
third_party/      fetched sources (react-native, hermes, deps) + vendored headers (SDL 2.0.4, stb)
```

## Build

Requirements: the webosbrew buildroot NDK in `~/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot`
(or `$WEBOS_SDK`), CMake ≥ 3.20, Ninja, Node ≥ 20, Python 3.

```sh
./scripts/fetch-deps.sh          # React Native 0.88.1, Hermes, boost/folly/glog/fmt/...
./scripts/build-hermes.sh        # host hermesc + armv7 libhermesvm
./scripts/codegen.sh             # RN core codegen (FBReactNativeSpec)
cmake -S runtime -B build/runtime-webos -G Ninja \
      -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/webos.toolchain.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build/runtime-webos
```

Release packages: configure with `-DRNW_DEV_TOOLS=OFF` (removes the test key FIFO).

## Run an app on a TV

The TV needs root SSH access (webosbrew) or Developer Mode. Put its IP in `.tv-host`.

```sh
cd examples/hello && npm install && npm run bundle && cd ../..
./scripts/package-app.sh examples/hello          # -> out/<id>_<version>_arm.ipk
./scripts/tv.sh install out/org.reactnative.webos.hello_0.1.0_arm.ipk
./scripts/tv.sh launch org.reactnative.webos.hello
./scripts/tv.sh log rnwebos                      # runtime + console.log output
./scripts/tv.sh shot screen.png
```

### Live development (Metro + Fast Refresh)

```sh
cd examples/hello && npx react-native start --host 0.0.0.0
./scripts/tv.sh sh 'echo <PC-IP>:8081 > /media/developer/apps/usr/palm/applications/<app id>/devserver'
./scripts/tv.sh launch <app id>
```

Edits to the JS now appear on the TV immediately. Delete the `devserver` file to go back to the
embedded bundle.

## How it works

`ReactCxxPlatform`, React Native's own pure-C++ host (used by Meta's Fantom test runner), provides
`ReactHost`: Hermes, Fabric's `Scheduler`, TurboModules, timers and dev support. This project
supplies the webOS platform underneath it:

- **Window**: LG's SDL2 fork gives a fullscreen Wayland surface and a GLES2 context through the
  webOS compositor on every release, and registers the app with the system app manager.
- **Mounting**: Fabric mutations are queued from the JS thread and applied on the UI thread to a
  retained view tree, which the GLES2 painter draws (SDF rounded rects, glyph atlas, textures).
- **Text**: a FreeType `TextLayoutManager` replaces upstream's cxx stub. The same layout code is
  used for Yoga measurement and painting.
- **TV input**: focusable views are never flattened. A spatial focus engine moves focus on the
  D-pad and delivers focus/blur/click through each view's event emitter, so `Pressable` works
  unchanged. BACK goes to `BackHandler`, and exits the app when unhandled.
- **Portability**: everything C++ is linked statically against a glibc 2.12 sysroot, and libraries
  whose SONAME moves between webOS releases (libcurl) are `dlopen`'d.
