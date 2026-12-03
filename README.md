# React Native for LG webOS

React Native apps running **natively** on LG webOS TVs: a native IPK (`"type": "native"`) with
Hermes, React Native's own C++ core (Fabric renderer, Yoga, TurboModules) and a GLES2 renderer.
No browser or WebView is involved.

`webos` is a React Native platform of its own: bundles are built with `--platform webos`,
`Platform.OS === 'webos'`, and `*.webos.js` files are picked up. The usual RN APIs work: `View`,
`Text`, `Image`, `ScrollView`, `FlatList`, `Pressable`, `Animated` (native driver), `BackHandler`,
`fetch`, `Platform.isTV`, and Fast Refresh from Metro.

## The `webos` platform

Structured like the other out-of-tree platforms (react-native-windows, -macos): one platform
package holding the JS and the native runtime, plus CLI and template packages.

- **Metro**: `withWebOS(config)` registers the `webos` platform. React Native splits a few modules
  per platform (`Foo.android.js`/`Foo.ios.js` behind a type-only `Foo.js`); `react-native-webos`
  mirrors react-native's layout with `Libraries/.../Foo.webos.js` variants (`Platform`,
  `BackHandler`, `TextInput`, `Alert`...), which the resolver serves for `webos`. No fork or copy
  of React Native.
- **React Native CLI**: `react-native.config.js` adds `run-webos`, `dev-webos`, `log-webos`,
  `bundle-webos`, `package-webos` and `install-webos` to `npx react-native`.
- **Native modules and components have webOS names and shapes**: `PlatformConstants` (osVersion,
  firmware, board), `WebOSApp`, `WebOSLuna`, `WebOSAlert`, the `WebOSTextInput` component.
- **Upstream patches** are minimal and tracked in `patches/react-native/` (the dev server
  requests `platform=webos`) and `patches/hermes/` (Intl on ICU's C API only, so it can run on the
  TV's own ICU).

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the design and the analysis of other native
webOS projects (Native Jelly/PlxNative, Moonlight, Kodi, Flutter).

## Status

| Area | State |
|---|---|
| Hermes V1 (armv7 softfp), bytecode bundles | ✅ |
| Fabric + Yoga + TurboModules (RN 0.88.1, upstream sources unmodified) | ✅ |
| One binary for every webOS: glibc ≤ 2.12 symbols, static C++ runtime, only stable SONAMEs linked | ✅ |
| Views: background, borders, per-corner radii, opacity, transforms, overflow clipping | ✅ |
| Text: FreeType, LG Smart UI fonts, weights/italic, wrapping, `numberOfLines`, script fallback, HarfBuzz shaping, Unicode bidi (Arabic/Hebrew, mixed direction, `writingDirection`, start/end alignment) | ✅ |
| Remote: D-pad spatial focus, `focusable`/`hasTVPreferredFocus`, onFocus/onBlur/onPress, BACK → `BackHandler` | ✅ |
| Focus control (react-native-tvos API): `TVFocusGuideView` (`destinations`, `autoFocus`, `trapFocusUp/Down/Left/Right`, `focusable={false}`, `setDestinations`), `nextFocusUp/Down/Left/Right` | ✅ emulator (webOS 6) |
| ScrollView / FlatList: native scrolling, reveal-on-focus, `onScroll` (virtualisation), `scrollTo` | ✅ |
| Image: http(s)/file, resizeMode, rounded corners, onLoad/onError | ✅ |
| `fetch` / XHR (TV's libcurl + CA store), WebSocket | ✅ |
| `webos` platform: `Platform.OS === 'webos'`, `*.webos.js`, Metro resolver | ✅ |
| Dev loop: Metro, Fast Refresh (the `devServer` launch parameter is honoured only for Developer Mode installs, `/media/developer/apps`) | ✅ |
| Animated with `useNativeDriver` (RN's C++ animated) | ✅ |
| Magic Remote: hover focus, click, wheel scroll | ✅ |
| Luna service bus from JS (`react-native-webos` `Luna.call/subscribe`) | ✅ |
| TextInput: native component + the TV's on-screen keyboard; single-line and `multiline` (wraps, grows or `numberOfLines`), `submitBehavior`; caret and selection (cursor keys, Shift, Home/End, Magic Remote click; `selection`, `setSelection`, `onSelectionChange`) | ✅ |
| Alert: native modal dialog driven by the remote; `Alert.prompt` (plain/secure text field, TV keyboard) | ✅ |
| CLI: `run-webos` / `dev-webos` / `log-webos` / ..., `--release`, `init` + template | ✅ |
| Developer Mode (LG's ares CLI): install, launch, close, log, dev | ✅ with LG's `@webos-tools/cli` 3.2.6 on a Beanjar webOS 6 VM (real Developer Mode SSH + key server); not yet on a non-rooted TV |
| `<Video>`: LG NDL media player (webOS 1-26), MP4 and HLS, `resizeMode`, `volume`/`muted`, `rate`, seek + `onSeek`, repeat, reopen, audio tracks (`audioTracks`, `selectedAudioTrack`), `onBuffer`, `loadTimeout`; HTTPS on webOS 1 via a loopback bridge | ✅ picture verified on a webOS 6.5 TV; playback on Beanjar webOS 1-26 (see docs/MATRIX.md) |
| Partial redraw | ✅ |
| `<Video>` subtitles: sidecar WebVTT/SRT (`textTracks`), HLS WebVTT renditions, `selectedTextTrack` (default: the TV's caption setting), `onTextTracks`, `onTextTrackDataChanged`, `subtitleStyle` | ✅ on the TV |
| Remote keys: `useTVEventHandler` / `TVEventHandler` (react-native-tvos names: play, pause, playPause, stop, rewind, fastForward, colours, channel, info, arrows, select) | ✅ emulator IR remote (webOS 6, 24); TV to check |
| App lifecycle: `AppState` (background/active, blur/focus), relaunch parameters (`addRelaunchListener`, `Linking` 'url' / `getInitialURL`), clean close; `<Video>` pauses in the background | ✅ emulator (webOS 6, 24); TV to check |
| react-native-reanimated 4: its API on the JS thread (no worklet runtime: shared values, animated styles and props, withTiming/withSpring/withDecay/..., scroll handlers, interpolate); layout animations accepted, not played | ✅ TV, emulator (webOS 1, 26) |
| lottie-react-native: `LottieAnimationView` rendered by ThorVG (MIT; `libthorvg.so`, packaged only into apps that use Lottie): JSON and URL sources, autoPlay, loop, speed, progress, resizeMode, play/pause/resume/reset and the three events | ✅ TV, emulator (webOS 1, 26) |
| Community libraries with a C++ core, built as native modules from the app's node_modules (`packages/react-native-webos/modules`, `scripts/build-modules.sh`) and packaged into apps that depend on the same version: react-native-nitro-modules (Nitro's core and `NitroModules`), react-native-mmkv (with Tencent's MMKV core; files in the app's data directory, kept across launches and reinstalls; encryption) | ✅ TV, emulator (webOS 1, 26) |
| Third-party native modules: shared libraries in the app's (or a dependency's) `webos/modules/`, packaged into `lib/modules/` and loaded at start; TurboModules and JSI host objects, built with `packages/react-native-webos/sdk` (header, CMake helper, example); a module built for another runtime ABI is refused | ✅ TV, emulator (webOS 1, 6, 26) |
| Memory pressure: the TV's level (normal / medium / low / critical) as `addMemoryLevelListener`, `AppState` 'memoryWarning' on low and critical; the runtime halves its image texture budget per level and runs Hermes's GC | ✅ emulator (webOS 1, 6, 26 under squeezed RAM) |
| AsyncStorage (`@react-native-async-storage/async-storage` v2 and v3) on DB8; needs `database.operation` in appinfo.json | ✅ emulator (kept across relaunch, reinstall, reboot); TV to check |
| `<Modal>` (above everything, focus kept inside, BACK → `onRequestClose`, `onShow`), `ActivityIndicator`, `Switch` (focusable, OK toggles) | ✅ emulator (webOS 6); TV to check |
| Errors: LogBox in development (its own surface over the app); in release a fatal JS error shows an error screen (Restart / Exit) instead of a blank app; native crashes recorded for the next launch (`getPreviousCrash()`); JS errors to your reporter through `ErrorUtils` | ✅ emulator (webOS 6); TV to check |
| Other apps: `launchApp(appId, params)`, `isAppInstalled(appId)`; `Linking.openURL` (http(s) in the browser), `Linking.openSettings` | ✅ emulator (webOS 6) |
| Network status: `@react-native-community/netinfo` (type ethernet/wifi/none, `isInternetReachable` from the TV's own check, change events) | ✅ emulator (webOS 6, link down/up); TV to check |
| Shadows (`boxShadow` incl. inset and spread, iOS `shadow*`) and gradients (`experimental_backgroundImage` linear/radial) | ✅ emulator (webOS 6); TV to check |
| Screensaver: allowed by default (OLED burn-in); held off while a `<Video>` plays and by `useKeepAwake` / `activateKeepAwake` (expo-keep-awake names) | ✅ emulator (timer resets seen); TV to check |
| Intl on the TV's own ICU (webOS 1-2: ICU 50 … webOS 26: ICU 74, full locale data; bridged by `src/platform/IcuBridge.cpp`, no size cost): `DateTimeFormat` (styles, components, time zones, `formatToParts` from ICU 57), `NumberFormat` (currency, percent, unit, compact, scientific, significant/fraction digits, signDisplay, `formatToParts`; number skeletons from ICU 62, older formatters before: no compact before ICU 56, unit symbols from a table before 62), `Collator`, `toLocaleString`, `toLocaleUpperCase`/`LowerCase`; `PluralRules`, `RelativeTimeFormat`, `ListFormat`, `Locale` (`maximize`/`minimize`) from `react-native-webos/intl.js` on the TV's ICU (relative time and lists from ICU 57, list types other than "and" from ICU 67; English before); default locale and time zone from the TV's settings | ✅ on the TV (ICU 62) and Beanjar webOS 1 (50), 4 (57), 26 (74) |
| `crypto.getRandomValues` / `crypto.randomUUID` (from `/dev/urandom`); `Platform.constants`: TV model, nduid, serial, memory, menu/format locale, country, clock, time zone | ✅ on the TV |
| Community libraries with iOS/Android native code, swapped by Metro for webOS implementations of the same API (`packages/react-native-webos/compat`, opt out with `withWebOS(config, {compat: {exclude: [...]}})`): react-native-device-info, react-native-localize, react-native-safe-area-context, react-native-linear-gradient, expo-linear-gradient, react-native-video, react-native-gesture-handler (Tap/LongPress on OK and pointer click; other gestures never activate; ReanimatedSwipeable / ReanimatedDrawerLayout opened from their refs) | ✅ on the TV (`apps/compat`: 28 of 29 checks pass) |

Verified on a real LG TV (webOS 6.5.3, Mali-G51) and on Beanjar VMs (see `docs/MATRIX.md`).

## Layout

```
packages/
  react-native-webos/            the platform package (like react-native-windows)
    Libraries/.../*.webos.js     webOS variants of RN's per-platform modules
    src/private/.../*.webos.js
    ReactWebOS/                  the native runtime (C++), built into the `rnwebos` binary
      src/platform/              SDL2 window (LG's fork), TV keyboard, dev key FIFO
      src/render/                mounting, view tree, GLES2 painter, focus, scrolling, images, Alert
      src/text/                  FreeType fonts, HarfBuzz shaping, layout, TextLayoutManager
      src/view-platform/         webOS view props (TV focus)
      src/components/textinput/  WebOSTextInput
      src/components/video/      WebOSVideoSurface (the <Video> view)
      src/modules/               TurboModules: PlatformConstants, WebOSApp, WebOSLuna, WebOSAlert, WebOSMediaPlayer
    index.js, metro.js, react-native.config.js
  @react-native-webos/cli/       React Native CLI commands + `react-native-webos init`
  @react-native-webos/template/  app template
apps/hello/                      sample app (TV catalogue)
cmake/                           webOS NDK toolchain, glibc-2.12 compat header
patches/react-native/, hermes/   tracked changes to upstream RN and Hermes (applied by fetch-deps)
scripts/                         fetch-deps, build-hermes, codegen, build-runtime, tv.sh, ...
third_party/                     fetched sources (react-native, hermes, deps) + vendored headers
docs/                            ARCHITECTURE.md, MATRIX.md
tools/vtgrab/                    developer frame grab of the TV's video output
```

The repository is an npm workspaces monorepo (like React Native's own): run `npm install` at the
root.

## Build the runtime

Requirements: the webosbrew buildroot NDK in `~/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot`
(or `$WEBOS_SDK`), CMake ≥ 3.20, Ninja, Node ≥ 20, Python 3.

```sh
./scripts/fetch-deps.sh          # React Native 0.88.1, Hermes, boost/folly/glog/fmt/...
./scripts/build-hermes.sh        # host hermesc + armv7 libhermesvm
./scripts/codegen.sh             # RN core codegen (FBReactNativeSpec)
./scripts/build-runtime.sh       # build/runtime-webos (dev) + build/runtime-webos-release
npm install                      # workspaces: packages + apps
./scripts/stage-runtime.sh       # the runtimes, stripped, into packages/react-native-webos/runtime
./scripts/build-modules.sh       # native modules for community libraries (Nitro, MMKV, ThorVG for Lottie)
```

## Run an app on a TV

An app keeps its webOS metadata in `webos/` (`appinfo.json` with `"type": "native"`, icons), next to
where `android/`/`ios/` would be, and uses `withWebOS()` in `metro.config.js`. Point it at a TV with
`.webos-device`: an IP for a rooted TV (root SSH; key via `$RNW_SSH_KEY`), or `ares:<device>` for a
Developer Mode TV set up with LG's `ares-setup-device` (see below).

```sh
cd apps/hello
echo <TV-IP> > .webos-device
npx react-native run-webos              # bundle -> Hermes bytecode -> .ipk -> install -> launch
npx react-native log-webos              # runtime + console.* output
npx react-native run-webos --release    # production JS + release runtime
```

### A TV in Developer Mode (no root)

Install LG's CLI (`npm install -g @webos-tools/cli`), turn on the Developer Mode app on the TV
(Dev Mode Status and Key Server on), then:

```sh
ares-setup-device -a mytv -i "host=<TV-IP>" -i "port=9922" -i "username=prisoner"
ares-novacom --device mytv --getkey     # asks for the passphrase the Developer Mode app shows
ares-device -i -d mytv                  # check: prints the TV's model and firmware
echo ares:mytv > .webos-device          # or --ares mytv on each command
npx react-native run-webos
```

`log-webos` reads the log with `ares-novacom --run` (LG's CLI allows `ares-shell` only for non-TV
profiles). The Developer Mode session expires after a while (50 hours at most); extend it in the
Developer Mode app.

### Live development (Metro + Fast Refresh)

```sh
npx react-native start --host 0.0.0.0   # Metro on this PC
npx react-native dev-webos              # the TV app loads its JS from Metro (launch parameter)
```

Edits appear on the TV immediately. `run-webos` goes back to the embedded bundle.

### A new app

```sh
npx react-native-webos init MyApp --id com.example.myapp
cd MyApp && npm install && echo <TV-IP> > .webos-device && npm run webos
```

Until the packages are published, set `RNW_LOCAL_REPO=<path to this repo>` for `init` to use this
checkout.

`scripts/tv.sh` remains for working on the runtime itself (`tv.sh shot screen.png` takes a
screenshot; `tv.sh sh 'echo down > /tmp/rnwebos-dev/keys'` injects a remote key in dev builds).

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
