# Handoff: React Native for LG webOS

Read this first if you are picking the project up. It covers the goal, the ground rules, where
things are, how to build and test, what works, what does not, and what to do next. Background and
design are in [architecture.md](../architecture.md). Per-release results are in [compatibility.md](../compatibility.md).

## 1. Goal

`webos` as a real React Native platform. An app ships as a **native** LG webOS app
(`"type": "native"` IPK, an ELF binary with Hermes, Fabric, Yoga, TurboModules and our own GLES2
renderer). It is **not** a web app and not a WebView. It should cover every webOS TV release
(1 → 26/"webOS 11"), structured like the other out-of-tree platforms (react-native-windows/-macos).

## 2. Ground rules (from the owner)

- **No Android identity or APIs.** `Platform.OS === 'webos'`, `*.webos.js` files, webOS-named
  modules (`PlatformConstants`, `WebOSApp`, `WebOSLuna`, `WebOSAlert`, `WebOSMediaPlayer`,
  `WebOSTextInput`, `WebOSVideoSurface`).
- **Commits:** use the repository's configured git identity (`git config user.name/email`, the
  owner). **Never add `Co-Authored-By`, `Claude-Session` or any other AI-attribution trailer.**
  History has already been rewritten once to remove them.
- Commit on `main` in small, described steps (see `git log` for the style: a subject, then what
  changed, then how it was verified).
- Follow upstream where it exists: RN's `ReactCxxPlatform` (`ReactHost`); LG's Flutter
  `video_player` plugin for media (NDL). Keep upstream patches minimal, in `patches/react-native/` and `patches/hermes/`.
- Don't change the TV's system configuration (LS2 roles, etc.) by hand. Get permissions the
  normal way (an installed app or service gets its role from appinstalld).

## 3. Repository map

```
packages/react-native-webos/          the platform package
  Libraries/.../*.webos.js            webOS variants of RN per-platform modules (Metro serves them)
  index.js, index.d.ts, luna.js, Video.js, metro.js (withWebOS), react-native.config.js
  intl.js                             Intl.PluralRules/RelativeTimeFormat/ListFormat/Locale (WebOSIntl)
  compat/                             webOS versions of iOS/Android-native community libraries,
                                      swapped in by Metro (metro.js COMPAT; opt out per package)
  sdk/                                native-module SDK: include/react-native-webos/NativeModule.h,
                                      cmake/NativeModule.cmake, example/, README.md
  modules/                            native modules for community libraries with a C++ core
                                      (Nitro's core, react-native-mmkv) and libthorvg.so (Lottie, SVG);
                                      modules.json maps npm packages to their libraries
  runtime/, prebuilt/                 staged binaries (gitignored): stage-runtime.sh, build-modules.sh
  ReactWebOS/                         C++ runtime -> the `rnwebos` binary
    CMakeLists.txt, cmake/ReactNative.cmake  (builds RN's C++ + Hermes linkage + SheenBidi)
    src/main.cpp                      launch args, ReactHost, main loop
    src/platform/                     SDLWindow, DevKeyFifo (dev key injection), VideoPlane
                                      (SDL exported video windows + NDL interposers), HttpsBridge,
                                      IcuBridge (the TV's ICU for Hermes's Intl), ModuleLoader
                                      (lib/modules/*.so), CrashReport
    src/render/                       GLMountingManager (mounting, focus, scroll, images, text,
                                      TextInput editor, dialogs, video surfaces), GLPainter, ...
    src/text/                         FontManager (FreeType, HarfBuzz dlopen), TextLayout (wrap,
                                      ellipsis, UAX#9 bidi), TextLayoutManager
    src/modules/                      TurboModules: WebOSModules, LunaServiceModule, AlertModule,
                                      MediaPlayerModule (NDL media), IntlModule, NetInfoModule,
                                      AsyncStorageModule
    src/components/{textinput,video}/ host components
    src/HttpClient.cpp, src/CurlApi.*  fetch/XHR over the TV's dlopen'd libcurl
    src/CurlCookies.*                  the app's cookie jar (a curl share handle), saved to <data>/cookies.txt
packages/@react-native-webos/cli/     run-webos, dev-webos, log-webos, bundle-webos,
                                      package-webos, install-webos; `react-native-webos init`
packages/@react-native-webos/template/ app template
apps/tests/                           every test in one app (src/pages.js: the menu's sections and pages):
                                      src/core (catalogue, input, effects...), src/libraries (a check
                                      per npm library: "COMPAT SUMMARY n/m" in the log), src/expo
                                      ("EXPO SUMMARY"), src/cinema and src/showcase (demo apps; showcase
                                      is the soak target: `scripts/soak-tv.sh MIN OUT showcase`)
patches/hermes/                       Intl on ICU's C API (applied by fetch-deps)
scripts/                              fetch-deps, build-hermes, codegen, build-runtime, stage-runtime,
                                      build-modules, mkipk.py, tv.sh
tools/vtgrab/                         dev tool: grab a frame of the TV's video output (webOS 5+)
third_party/                          fetched (gitignored): react-native, hermes, deps, sheenbidi,
                                      tv-native-apis, webos-userland, icu (74.2 headers), mmkv
                                      (Tencent MMKV 2.4.1 core), thorvg (1.1.4); vendored: webos-headers, stb
docs/                                 user docs; development/ (this file, testing, releasing)
```

## 4. Build

Toolchain: webosbrew buildroot NDK at `~/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot`
(GCC 16, glibc 2.12 sysroot, armv7 softfp NEON). Everything C++ is static. Only stable SONAMEs
are linked (SDL2, GLESv2, EGL, wayland, glib, luna-service2). curl, HarfBuzz and NDL are dlopen'd.

```sh
./scripts/fetch-deps.sh        # RN 0.88.1, Hermes, boost/folly/..., SheenBidi, LG headers (pinned)
./scripts/build-hermes.sh
./scripts/codegen.sh
./scripts/build-runtime.sh     # build/runtime-webos (dev, RNW_DEV_TOOLS) + build/runtime-webos-release
npm install                    # workspaces
./scripts/stage-runtime.sh     # stripped runtimes -> packages/react-native-webos/runtime/
./scripts/build-modules.sh     # Nitro, MMKV, ThorVG from node_modules -> .../prebuilt/<package>/
# incremental:  cmake --build build/runtime-webos && cmake --build build/runtime-webos-release
# The CLI takes the runtime from packages/react-native-webos/runtime/ before build/: run
# stage-runtime.sh after every runtime build, or apps ship the old one.
cd apps/tests
npx react-native package-webos # bundles the JS, then writes build/webos/<id>_<ver>_arm.ipk
npx react-native run-webos     # bundle + package + install + launch on .webos-device
```

## 5. Test setup

### Real TV
- LG OLED65C1, webOS 6.5.3, rooted; its address in `.tv-host` and the apps' `.webos-device`
  (both gitignored). SSH key `~/.ssh/lg_webos` (`export RNW_SSH_KEY=~/.ssh/lg_webos`). It is
  often switched off: check with `scripts/tv.sh sh true`.
- `scripts/tv.sh`: `install IPK`, `launch APPID ['{"params"}']`, `close`, `log rnwebos`,
  `sh 'cmd'`, `shot file [DISPLAY|VIDEO|GRAPHIC]` (the screenshot service has no video plane).
- Remote keys in dev builds: `echo ok > /tmp/rnwebos-dev/keys` (also `up/down/left/right/back`,
  `text …`, `backspace`, `home`, `end`, `delete`, `shift+left`, `ctrl+a`, `pointer x y`, `click`,
  `wheel n`).
- Developer Mode on Beanjar (LG's real flow; the container's own `ares-*` are Beanjar's native
  clones, not LG's): LG's CLI is in `~/beanjar-lab/home/webos-tools` (npm `@webos-tools/cli`,
  run with the container's node: `. ~/ares-env.sh`). Device `webos6vm` (127.0.1.7:9922, prisoner)
  is set up; the key's passphrase is `luna://com.palm.service.devmode/getPassphrase` in the VM
  (what the Developer Mode app shows). The interactive passphrase prompt of `--getkey` needs a
  tty; `ares-setup-device -m NAME -i privatekey=NAME_webos -i passphrase=XXXXXX` sets it. The
  host can't reach the VMs (pasta network), so run the CLI inside the container:
  `~/beanjar-lab/home/arestest` (cli + webos/ + the ipk, `.webos-device` = `ares:webos6vm`).
- Runtime log: `/tmp/<appId>.log`, one per app (each app's jail runs as its own user, so a shared file was unwritable for a second app) (`npx react-native log-webos`). stdout and stderr both append to it (with stdout opened "w" they overwrote each other's lines).
- `vtgrab` (dev app `org.reactnative.webos.vtgrab`; build and install steps in
  `tools/vtgrab/README.md`, reinstall if it is missing) grabs a decoded video frame:
  `/media/developer/apps/usr/palm/applications/org.reactnative.webos.vtgrab/vtgrab display /tmp/f.ppm`.

### Beanjar VMs (webOS firmware in QEMU)
- Runs in the rootless podman container `beanjar`. Use `podman exec beanjar bash -lc '…'`.
  `~/beanjar-lab/home` is the container's `$HOME`.
- VMs are x86-64 KVM guests. The TV's ARM userland runs under `qemu-arm`. Good for
  compatibility, **not** for CPU timings.
- VMs: `webos1 webos2 webos3 webos3-5 webos4-lk webos4-5-um webos5 webos6 webos6-k7lp webos22
  webos23 webos24 webos25 webos26`, plus the older `webos4` (SK8000) and `webos4-5` (OLED C9).
  **For webOS 4/4.5 use `webos4-lk` (W18R) and `webos4-5-um` (UM7500 W19P)**: the maintainer's
  tested boards.
- Test scripts: `scripts/beanjar/matrix.sh` (every test on each VM, two boots) and
  `scripts/beanjar/only.sh` (one compat check alone); see [testing](testing.md). Older one-off
  scripts in `~/beanjar-lab/home`: `rn-matrix.sh`, `video-case.sh`, `video-try.sh`,
  `launch-loop.sh`, `install-loop.sh`, `media-probe.sh`.
- Beanjar 0.9.0 since 2026-12-05 (`~/beanjar-lab/image/Containerfile`, `run-container.sh`
  recreates the container; VMs and firmware live outside it and survive).
- Copy an IPK in with `cp …ipk ~/beanjar-lab/home/x.ipk`, then use `~/x.ipk` inside.
- Firmware comes from the tv.slada.sk archive (index `processed_fw.json`).
  `~/beanjar-lab/downloads/fetch2.py pick.json` downloads and SHA-checks it.
- Beanjar limits (report to its maintainer, don't work around):
  1. Its media helper does not decode the **video** of NDL URL playback (no decoder, no
     packets; audio decodes). VM screenshots show a black video box. Judge playback by events
     and the advancing `currentTime`.
  2. After one playback it keeps that pipeline's decoder sessions open. **A second video in the
     same VM boot never starts**, so test one playback per fresh boot.
  3. The `webos4-5` (OLED C9) image has no emulated LX decoder. The `webos6` (W21O) image also
     fails to decode.
  4. On the `webos4` (SK8000) image `tvservice` sometimes aborts about a minute into the boot and stays
     down (`dmesg | grep 'tvservice main'`; on a release TV its init script reboots the set). Any app
     launched then hangs on the splash: on webOS 3–4.5 LG's `SDL_Init` asks tvservice for `panelInch`
     (`tv.systemproperty`) and waits for the reply with no timeout. Reboot the VM.

## 6. Status (all committed on `main`)

Verified on the real webOS 6.5 TV and on Beanjar webOS 1–26 unless noted (details in docs/compatibility.md).

| Area | State |
|---|---|
| Hermes V1 (Intl on the TV's ICU: patches/hermes), Fabric, Yoga, TurboModules (RN 0.88.1, unmodified) | ✅ |
| One binary for webOS 1–26 | ✅ all VMs start and draw |
| Views: backgrounds, borders, radii, opacity, transforms, clipping | ✅ |
| Text: FreeType, LG fonts, weights/italic, wrap, numberOfLines, script fallback, HarfBuzz | ✅ |
| **Bidi (UAX #9 via SheenBidi)**: RTL, mixed direction, writingDirection, start/end align | ✅ webOS 24 VM and the TV |
| Remote focus, BackHandler, Magic Remote pointer/click/wheel | ✅ |
| `Keyboard`: `keyboardWillShow`/`DidShow`/`WillHide`/`DidHide` (DidShow when the TV reports the panel up; hides by the app or the TV), `endCoordinates` 0,620 1920×460 (0 high when hidden), `isVisible()`, `metrics()`; `Keyboard.dismiss()` ends the edit and hides the panel | ✅ TV (`{"screen":"input","noFocus":true,"dismissAfter":3000}`) |
| `AccessibilityInfo` (`.webos.js`; RN's took the iOS path and every query rejected): the TV's settings through `com.webos.settingsservice`, each key subscribed on its own on first use: screen reader / accessibility service = Audio Guidance, high text contrast = High Contrast, grayscale = `adjustments.blackAndWhite`, invert colours = `adjustments.colorInversion`, reduce transparency = Menu Transparency off; bold text, reduce motion, darker colours, cross-fade: false. Change events for each. `announceForAccessibility(WithOptions)` speaks through `com.webos.service.tts/speak` while Audio Guidance is on (`queue`/`priority: 'low'` don't interrupt), then `announcementFinished` | ✅ TV (`{"a11y":true}`: values, TTS reachable from the app, `reduceTransparencyChanged` both ways). Other webOS versions: to check |
| Fonts shipped by the app: `webos/fonts/`, and the `.ttf`/`.otf` files of the app's `react-native.config.js` `assets` and its direct dependencies' `dependency.assets` (react-native-asset's folders), packaged into `fonts/`. Indexed at start by family, PostScript name, file name, OS/2 weight and italic: `fontFamily` takes a family with `fontWeight`/`fontStyle` (CSS matching: style, then nearest weight; FreeType emboldens or slants when no face fits), a PostScript name or a file name; unknown families fall back to LG's font | ✅ TV (`{"screen":"fonts"}`, DejaVu Serif Regular + Bold) |
| Focus restore: when the focused view goes (a screen popped, unmounted, hidden) focus returns to the latest view focused before it that is still there (history of 64); `hasTVPreferredFocus` takes focus once per mount (or when the prop turns on), not again when its screen shows again; the previously focused view always gets `onBlur` | ✅ TV (`apps/tests`'s showcase: BACK from Details lands on the card it was opened from, the row's scroll kept) |
| react-native-screens (react-navigation native-stack, stack, bottom-tabs): swapped by file (`COMPAT_FILES` in metro.js, `compat/react-native-screens/`). `core.js` counts webOS as a native platform (the library only does for iOS/Android/Windows, so its `Screen` was a plain view that dropped `stackAnimation`, the lifecycle callbacks and `onHeaderBackButtonClicked`). `ScreenStack`: only the top screen shows; those under it stay mounted at opacity 0 (not painted, not focusable); a push animates the new screen in by `stackAnimation` (default/slide_from_right, slide_from_left, slide_from_bottom, fade, fade_from_bottom, none; 250 ms), a pop animates the leaving screen out (its last element kept rendered meanwhile); sends onWillAppear/onAppear/onWillDisappear/onDisappear around them. Header (`ScreenStackHeaderConfig` + subviews), drawn as views: 88 px bar with title, colours, shadow, `headerLeft`/`headerRight`/`headerTitle` views as react-navigation packs them for Android (its only non-iOS branch; kept rather than copying its file), a back arrow from the second screen (Magic Remote pointer; takes no focus, BACK goes back), or `headerBackIcon` (react-native-screens' unsized `<Image>`, drawn 40×40 contain); titles cut short with an ellipsis before the views beside them (side views keep their width); `headerTitleAlign: 'center'` centres the title on the bar between insets as wide as the wider side (subviews report where they end); `headerSearchBarOptions`: `utils.js` makes the search bar available on webOS and `SearchBarNativeComponent.js` draws it as a TextInput in the row (focusable with the remote; onChangeText, onSearchFocus/Blur, onOpen/onClose, onSearchButtonPress on submit, the focus/blur/clearText/setText/cancelSearch commands). The centred title is react-navigation's own `HeaderTitle` at its 18 px default unless `headerTitleStyle` sets a size; opaque headers move the screen down, transparent ones float. `ScreenContainer`: a view; inactive screens (activityState 0) hide | ✅ TV (`{"test":"stack"}` in apps/tests: long and centred titles cut, back icon, search bar focused with UP (typing not tried: the TV keyboard crash), six headers, fade / slide-from-bottom / pop mid-way at 3 s; react-navigation compat checks 3/3; `apps/tests`'s showcase) |
| ScrollView/FlatList, Image, fetch/XHR, WebSocket, Animated (native driver) | ✅ |
| Cookies (`src/CurlCookies.cpp`): one jar, a curl share handle, for fetch/XHR, `expo/fetch`, file transfers and the media HTTPS bridge, as Android's networking keeps them; cookies with an expiry are saved to `<RNW_DATA_DIR>/cookies.txt` (Netscape lines through `CURLINFO_COOKIELIST`, 3 s after a request and when the app goes to the background) and read at the first request; session cookies end with the app. `Networking.clearCookies` empties it (`patches/react-native/0002-networking-clear-cookies.patch`: upstream's C++ module never called its callback). `withCredentials` is ignored, as on Android; `expo/fetch`'s `credentials: 'omit'` sends and keeps none | ✅ Beanjar webOS 1, 6 (the Expo page's `cookies`) |
| Luna bus (`Luna.call/subscribe`, media calls via a `com.webos.media.client.*` name) | ✅ |
| TextInput (single line and `multiline`, `numberOfLines`, `submitBehavior`, TV keyboard; the UI pans above the keyboard), Alert, `Alert.prompt` | ✅ on the TV |
| TextInput caret and selection: arrows (Shift selects, RTL lines reversed), Home/End, Up/Down by line, Delete, Ctrl+A, a Magic Remote click places the caret; `selection`, `setSelection()`, `onSelectionChange` (UTF-16) | ✅ on the TV with injected keys (`shift+left`, `ctrl+a`, `home`, `delete` in the key FIFO) |
| CLI (run/dev/log/bundle/package/install, --release, init + template), Metro, Fast Refresh | ✅ |
| `<Video>` (LG NDL URL player) | ✅ picture seen on the TV (webOS 6.5). Plays on VMs webOS 1, 2, 3, 3.5, 4 (LK), 4.5 (UM7500), 5, 6-k7lp, 22–26 |
| `<Video>`: `resizeMode` contain/cover/stretch, `volume`/`muted`, `rate`, seek, repeat, HLS | ✅ on webOS 24 VM; resizeMode and rate checked on the TV with vtgrab (volume heard: **untested**) |
| `<Video>`: `loadTimeout` → onError, `onSeek` (seekDone), audio tracks (`onLoad.audioTracks`, `selectedAudioTrack`) | ✅ on the TV. Track switching: progressive media; HLS/DASH on VMs only so far (§7) |
| `<Video>` subtitles: `textTracks` (WebVTT, SRT), an HLS stream's WebVTT renditions, `selectedTextTrack` ('system' follows the TV's caption setting), `onTextTracks`, `onTextTrackDataChanged`, `subtitleStyle` | ✅ on the TV (sidecar SRT; Apple's bipbop HLS: cue matches the player's position and the paused frame). Beanjar webOS 1 and 26: a sidecar WebVTT over HTTPS fetched, cues shown in order (webOS 1 skipped one in the first seconds while its position reports settled). The VMs can't reach this PC's LAN: serve test files from the internet |
| `<Video>` reopen after close | ✅ on the TV: BACK, open again, plays in the pooled window (Beanjar can't test it, limit 2) |
| HTTPS video on webOS 1 (NDL is http-only there) | ✅ loopback bridge `platform/HttpsBridge` |
| Screensaver allowed by default (OLED burn-in); held off while a `<Video>` plays and by `useKeepAwake`/`activateKeepAwake` (expo-keep-awake names), by resetting the TV's `[TIMER]ScreenSaver:<s>` in `com.webos.service.nop` every 30 s | ✅ Beanjar webOS 6 (ls-monitor: the timer expires without a request, is reset with one). The TV and the playing-video path: to check |
| AsyncStorage (`@react-native-async-storage/async-storage` v3 `RNAsyncStorage` incl. `legacy_*`, and v2 `RNCAsyncStorage`) on DB8, kind `<appId>.asyncstorage:1`, in the app's own name through libhelpers' `HLunaServiceCall`; needs `database.operation` (in the template) | ✅ Beanjar webOS 6: get/set/remove/merge/keys/clear, Unicode, 2 MB values, 1000 keys in 0.8 s; kept across relaunch, reinstall and a VM reboot; first read 60–90 ms. Demo `{"storage":true}`. The TV and other webOS versions: to check |
| App lifecycle: `AppState` ('background' when another app or Home is in front, 'active' back; `blur`/`focus`), relaunch parameters (`addRelaunchListener`, `Linking` 'url' and `getInitialURL()` from `contentTarget`/`target`/`url`; the window is raised), close quits cleanly (players released first), `<Video>` pauses in the background and plays on, nothing is drawn in the background, `Linking.openURL` (http(s) in the browser), SIGPIPE ignored | ✅ Beanjar webOS 6 and 24 (24 with a playing video: paused at background, playing again from the same position on relaunch). The TV: to check (Recent list, power off/on, `ares-launch --close`) |
| Remote keys to JS as react-native-tvos sends them (`useTVEventHandler`, `TVEventHandler.addListener`, `LegacyTVEventHandler`; 'onHWKeyEvent'): play, pause, playPause, stop, rewind, fastForward, next, previous, colours, channelUp/Down, info, and the arrows/select after focus. All keys go through `webKeyCode()` (LG's SDL scancodes, then keysyms) | ✅ Beanjar webOS 6 and 24 with its IR remote (`beanjar vnc start`, `beanjar remote press`): every key's code and event; the hello player's Pause/Play/FF/RW/Stop on webOS 24. The TV's own remote: to check |
| Stuck keys: every key-up JS got the down of reaches JS, even while an Alert or a TextInput edit owns the remote (OK on a TextInput used to give `select` down without its up); on blur/background each key JS still holds gets a synthesized up (`[key] N released (focus lost)`) and Shift/Ctrl are cleared; repeats and ups of a key pressed before focus was lost are ignored (it must be pressed again). Dev FIFO: `press X`, `repeat X`, `release X` | ✅ on the TV: Fast-forward held while Settings opened over the app (`{"launch":"com.palm.app.settings"}`), OK on a TextInput (`{"screen":"input","noFocus":true}`) |
| `<Modal>`: content laid out at the screen's size (the native side updates `ModalHostViewState`, which RN's C++ platform leaves at 0x0), painted above every surface from the screen's origin, focus held in the topmost modal and given back on close, BACK → `onRequestClose` (not BackHandler) while one is shown, `onShow` | ✅ Beanjar webOS 6 (`{"screen":"components","modal":true}`) |
| `ActivityIndicator` (`.webos.js`: a ring of dots turned by the native driver; small 20, large 36, a number; `animating`, `hidesWhenStopped`, `color`) and `Switch` (`.webos.js`: focusable track and thumb, OK toggles, `trackColor`, `thumbColor`, `ios_backgroundColor`, `disabled`, `onValueChange`/`onChange`) | ✅ Beanjar webOS 6 (`{"screen":"components"}`) |
| Shadows and gradients in the painter: `boxShadow` (outer, inset, spread, several; a blurred rounded rect, Gaussian edge by the logistic approximation), iOS `shadowColor/Offset/Opacity/Radius` on views with a background or border (sigma = `shadowRadius`), `experimental_backgroundImage` linear (angles, corner keywords) and radial (circle/ellipse, size keywords and lengths, position) gradients, up to 8 colour stops, painted in CSS order. (`backgroundSize/Position/Repeat`, `filter` and Android `elevation`: rows below.) Both shaders are skipped if they fail to link (Mali-4xx untested) | ✅ Beanjar webOS 6 (`{"screen":"components"}`) |
| Errors and crashes: development bundles show LogBox (RN's C++ `LogBoxModule` with our `SurfaceDelegate`: the "LogBox" app key as surface 11, painted over the app, focus held in it, BACK minimises it). A fatal JS error reaching native (release bundles; RN sends dev ones to LogBox only) opens a native error screen: "Something went wrong", the message (and the top frames in dev runtimes), Exit (BACK) and Restart (the clean close, then `execv` of the same executable and arguments in the same process, descriptors closed first). Apps report JS errors with `ErrorUtils.setGlobalHandler`. Native crashes (`platform/CrashReport`): SIGSEGV/BUS/ILL/FPE/ABRT write `/tmp/<appId>.crash` (signal, address, time, backtrace, the log's last 8 KB) from an alternate stack with async-signal-safe calls, then die as before; an uncaught C++ exception's `what()` is logged first; the next launch reads and removes it: `getPreviousCrash()` | ✅ Beanjar webOS 6: `{"crash":"js"}` in dev (LogBox, BACK back to the app) and release (screen, Restart: same pid, new run, still in the app manager's list; BACK: exit); `kill -SEGV` then relaunch: the record reaches JS and is removed |
| `@react-native-community/netinfo` (its `RNCNetInfo` module, `modules/NetInfoModule`): `connectionmanager/getStatus` subscribed for the app's life; wired → `ethernet`, wifi → `wifi` (ssid; no strength/bssid), wan → `cellular`, else `none`; `isInternetReachable` from the manager's `onInternet` / `isInternetConnectionAvailable`, so the library makes no reachability requests; `fetch('wifi'|'ethernet')` per interface; changes as `netInfo.networkStatusDidChange`. (The library's own quirk: `fetch('wifi')` while on ethernet sets `isInternetReachable` false for a moment, as on Android) | ✅ Beanjar webOS 6: `{"net":true}`; eth0 down/up in the VM: none → ethernet without internet → with internet. The TV over Wi-Fi: to check (ssid, and whether `getStatus` gives a signal level) |
| Opening other apps: react-native-webos `launchApp(appId, params)` (`applicationManager/launch`; a deep link is usually `contentTarget`), `isAppInstalled(appId)` (`getAppInfo`: false for an unknown id) | ✅ Beanjar webOS 6 (`{"launch":"com.palm.app.settings"}`: installed true, no.such.app false, Settings opened over the app, which got `blur`, then `focus` when it closed) |
| Intl on the TV's own ICU (`IcuBridge`: dlopens the newest `libicui18n.so.N`, calls its `_N`-suffixed functions; Hermes built with Intl against ICU 74's C headers, `patches/hermes`): Collator, DateTimeFormat (+ `formatToParts` from ICU 57), NumberFormat (skeletons from ICU 62, `unum_*` before), locale case mapping, default locale and time zone from the TV's settings; `intl.js` adds PluralRules (every ICU), RelativeTimeFormat and ListFormat (ICU 57+, English before; list types other than "and" from ICU 67), Locale (`maximize`/`minimize`) | ✅ TV (ICU 62), Beanjar webOS 1 (50), 4 (57), 26 (74). ICU per release: 1–2 50, 3 53, 4 57, 5–6 62, 22–23 66, 24–25 70, 26 74 |
| `crypto.getRandomValues`/`randomUUID` (`/dev/urandom`), `PlatformConstants` model, ids, RAM/storage, MACs, UI/format locale, country, time zone, app title/version | ✅ TV |
| Community libraries swapped by Metro for webOS versions (`compat/`): react-native-device-info, -localize, -safe-area-context, -linear-gradient, expo-linear-gradient, react-native-video, react-native-gesture-handler (Tap/LongPress; others never activate) | ✅ TV (`apps/tests`'s library) |
| Third-party native modules: `webos/modules/*.so` of the app and of every package it depends on (transitively) → `lib/modules/`, dlopened at start (`ModuleLoader`), their TurboModules after the runtime's. SDK in `sdk/`: a module carries its own static libstdc++ and copies of JSI's/TurboModule's out-of-line code, exports only `rnw_native_modules`; the runtime exports nothing (exporting its C++ would cost 1.2–2.3 MB). ABI string (module API, RN, GCC, C++ string ABI) checked at load. `RNW_DATA_DIR`: `<app>/.data` if the app dir is writable (kept across reinstalls), else `/.data` in the jail | ✅ TV, Beanjar webOS 1, 6, 26 (example module; an altered ABI refused on the TV) |
| Nitro Modules (`libNitroModules.so`: Nitro's C++ core + webOS ThreadUtils/logger + the `NitroModules` TurboModule) and react-native-mmkv 4 (`libNitroMmkv.so` + MMKV core 2.4.1), built from node_modules by `scripts/build-modules.sh`, packaged only into apps with the same library version. Nitro views are not supported (they need Fabric's C++) | ✅ TV: get/set, encryption, buffers, kept across launches and a reinstall; Beanjar webOS 1, 26 |
| Memory pressure: the TV's level (normal/medium/low/critical) by polling `com.webos.memorymanager/getCurrentMemState` every 2 s (webOS 3+), the `/com/webos/memory` signal on webOS 1–2; each level halves the image texture budget; entering low/critical sends `AppState` 'memoryWarning' and runs Hermes's GC; `addMemoryLevelListener` | ✅ Beanjar webOS 1, 6, 26 with RAM filled until the manager reports low |
| react-native-reanimated 4 (and react-native-worklets) on the JS thread (`compat/react-native-reanimated.js`; no worklet runtime, by decision): shared values animate in `requestAnimationFrame`, Animated components apply each frame with `setNativeProps` (layout props too). useSharedValue, useDerivedValue, useAnimatedStyle/Props (animations as style values too), inline shared values in styles, useAnimatedReaction, useAnimatedRef, useAnimatedScrollHandler, useScrollOffset, useFrameCallback; withTiming/Spring/Decay/Delay/Sequence/Repeat/Clamp, cancelAnimation, defineAnimation, interpolate(Color), Easing, measure, scrollTo, runOnJS/UI. Layout animations: `entering`, `exiting` and `layout` with Reanimated's own builders (its `lib/module` layoutReanimation files, their `animation`/`util`/`commonTypes`/`Easing`/`common` imports swapped by metro for `compat/react-native-reanimated/`): every preset, `Keyframe`, the transitions, modifiers and `withCallback`. Frame values (originX/Y, width/height) become translate/scale of the laid-out view (content scaled, not laid out again); frames come from `getBoundingClientRect(node, false)` (`measure` includes transforms). entering: initial values from the first render, measured in the layout effect, then the view's style back (`setNativeProps`). exiting: the view is marked (`rnwExiting` command; rendered `collapsable={false}` so its children stay its children) and the runtime keeps a removed subtree holding a marked view as a ghost (`GLMountingManager::captureGhosts`), painted at its old index, animated by `rnwGhost` commands (opacity, transform, backgroundColor), dropped on `rnwGhostDone` or 5 s without frames; a removed parent's marked children still play. layout: on `onLayout` (the new frame shows for a frame first). Not: shared element transitions. Compat modules now apply only to packages the app has installed (a library's optional `require` of one it lacks still fails) | ✅ TV (a spring moved the view 80 px; a `withTiming` opacity in the style; `{"test":"layout"}` in apps/tests: five entering presets and a Keyframe, SlideOutDown with LinearTransition closing the gap, a removed row's cards exiting, every callback), Beanjar webOS 1, 26 |
| lottie-react-native: its `LottieAnimationView` drawn by ThorVG 1.1.4 (MIT, software rasterizer with NEON, in `libthorvg.so`, 420 KB, built by `scripts/build-modules.sh` and packaged only into apps that depend on lottie-react-native; the runtime dlopens it with the first animation). Sources: JSON (`require('x.json')`, objects), http(s)/file URLs, `sourceName`; `.lottie` files (`render/DotLottie`: dotLottie v1 and v2 zips, inflated with the TV's zlib, dlopened; the manifest's first animation, its images put inline as data: URIs; `{"test":"lottie"}` plays one of each). `autoPlay`, `loop`, `speed` (negative plays backwards), `progress`, `resizeMode` (contain, cover, center), `play(start, end)`, `pause`, `resume`, `reset`, `onAnimationLoaded/Finish/Failure`. Each frame is rendered at the view's size in pixels (at most 1920×1080) into a texture. `colorFilters` (`render/LottieColorFilters`): applied to the JSON before ThorVG loads it (ThorVG only overrides slots a file names), as lottie-react-native on Android: keypath + `.**`, `*`/`**` wildcards, matched on layer, group and content names through shape groups and precomps; fills, strokes, gradient stops and solid layers take the colour (SRC_ATOP: alpha kept, times the colour's); a precomp reached through a match is copied, so its other uses keep their colours; a change rebuilds the animation at the same frame; a keypath matching nothing is logged (`{"test":"lottie"}` in apps/tests). Not done: text filters, text layers' colours under colorFilters, expressions (ThorVG's JerryScript left out), image files of an animation from http(s). Image files (`u` + `p`, not embedded) are read and put inline as data: URIs (`inlineLottieImages`): `imageAssetsFolder`/<name> in the app (Android's way), else beside the animation's file, else the app's <u><name> | ✅ TV (played to the end in 1.9 s for 2 s; screenshots mid-play and at the end), Beanjar webOS 1, 26 |
| react-native-svg (`compat/react-native-svg.js`, `{"test":"svg"}` in apps/tests): its API again on two host views, `WebOSSvgView` (the `<svg>`) and `WebOSSvgNode` (each element: tag + attribute text); the runtime rebuilds the document from the mounted nodes and ThorVG (`libthorvg.so`, now with its SVG loader; packaged for apps depending on react-native-svg) draws it into a texture at the view's pixel size, again only when the document or size changes. Elements are real React components, so app components and JS-driven Animated inside `<Svg>` work. Props: presentation attributes (camelCase or in `style`), RN colours (normalised to rgb/rgba), RN-style and react-native-svg transforms (`rotation`, `scale`, `origin`, `x`/`y` on `G`), arrays for `points`/`strokeDasharray`. Drawn on the TV: shapes, paths, linear/radial gradients, clip paths, masks, `Use` + `Symbol`, patterns, `currentColor`, `Text`/`TSpan` (the TV's LG Smart UI font, or the app's fonts by family), `SvgXml`/`SvgCss` (CSS `<style>`) and `SvgUri`, `preserveAspectRatio`. `Image`: data: URIs and files go to ThorVG as they are, http(s) images are downloaded in JS (XHR arraybuffer) and given as data: URIs (PNG, JPEG, WebP, GIF's first frame, SVG; ThorVG's WebP and GIF loaders are built in, and `patches/thorvg/0003-svg-gif-images.patch` lets an SVG `<image>` take a GIF; react-native-svg draws a GIF's first frame on Android and iOS too, so this is not a limit). Bold: ThorVG outlines text of weight ≥ 600. `textAnchor` with `TSpan`s: `patches/thorvg/0001-svg-text-anchor-chunks.patch` anchors each text chunk as one line. Presses: an element with press props is wrapped in a `Pressable`; `appendSvgChildren` makes a focusable view inside an `<svg>` a `<g id="rnw<tag>">`, `SvgRenderer` keeps that document's ThorVG canvas and gives each such element's bounds (`tvg_paint_get_aabb`; its focus frame, from the first draw) and shape (`tvg_paint_intersects`, ±3 px: the pointer). Not done: `ForeignObject`, filters other than blur and drop shadows, weights other than bold, touch-move events; `TextPath` only in part (docs/limits.md) | ✅ TV, Beanjar |
| CSS `filter` (`{"test":"effects"}` in apps/tests): the colour functions (brightness, contrast, grayscale, hue-rotate, invert, saturate, sepia) as one 4x5 matrix per chain (the Filter Effects spec's), composed with filtered ancestors' (`FilterScope` in `GLMountingManager`), and applied in every shader to straight colour (`filt()` in `GLPainter`'s shared GLSL; recorded per draw call like the rounded clip, so partial redraw sees changes). `opacity()` multiplies the view's opacity; `drop-shadow()` of a view with a background or border is its box's shadow (not the shape of text or image alpha). `blur()`: `GLPainter::pushBlur/popBlur` record the box and subtree as one layer call (its hash covers its calls, its rect grows by 3 sigma), replayed into an offscreen texture (at 1/k resolution so sigma <= 4 texels; per nesting depth, grown as needed), blurred in two 25-tap passes and composited within the damage; several blurs in one chain combine | ✅ TV (`{"screen":"blur"}`: 2, 8, 24 px, nested, with grayscale) |
| Android `elevation`: React Native's C++ props drop it outside Android, so `View` is registered with a webOS shadow node (`components/view/WebOSView`: RN's `ViewShadowNode` flattening rules, copied, plus `elevation` in `WebOSViewProps`). The painter casts it as Android does: only from a view with a background, not when it sets `boxShadow` or iOS's `shadowOpacity`; an ambient shadow and a key one from a light 600 dp above the top of the screen, so the key shadow's offset grows the lower the view sits; in `shadowColor` when set | ✅ TV (`{"screen":"blur"}`: the same cards at the top and bottom) |
| `backgroundSize` / `backgroundPosition` / `backgroundRepeat` for `backgroundImage` gradients (RN's only images): each layer's tile (lengths, percentages; auto, cover and contain are the box, gradients having no size of their own), placed as CSS (percentages align the tile's point with the box's; right/bottom offsets), repeated per axis in the gradient shader (`uTile`, `uRepeat`) or drawn once; lists cycle per layer. `round` fits whole tiles, stretched; `space` repeats without spacing | ✅ TV (`{"screen":"effects"}`: stripes, centred no-repeat, repeat-x at bottom, two layers, round, right 10px top 20%) |
| `Dimensions`/`PixelRatio`/`useWindowDimensions`: window and screen 1920×1080 points, scale = drawable pixels per point, fontScale 1 (RN's C++ `DeviceInfo` is a 1280×720 placeholder with scale 0: `PixelRatio.get()` was 0 and pixel rounding NaN) | ✅ TV, Beanjar webOS 1, 26 (flash-list) |
| Security: the `devServer` launch parameter only for Developer Mode installs (`/media/developer/`) | ✅ TV |
| webOS 1–3 lifecycle: no `registerApp` there ("Unknown method"): `registerNativeApp`, whose replies say `message` not `event` and add `nid`/`launchHidden`/`@system_native_app` to the parameters | ✅ Beanjar webOS 1, 3 (relaunch, close), 4 and the TV (registerApp) |
| Developer Mode (ares) transport | ✅ install/launch/close/log/dev with LG's `@webos-tools/cli` 3.2.6 against Beanjar webOS 6's Developer Mode (prisoner@9922, key server 9991, encrypted key + passphrase); a real non-rooted TV still untested |

### How video works (short)
- `Video.js` → `WebOSVideoSurface` host view. The runtime creates an SDL exported window per
  surface (webOS 5+), sends its id to JS, places it over the view, and punches a transparent hole
  in the UI.
- `MediaPlayerModule` drives `libNDL_media.so.1`:
  - webOS 26: `InitWithWindowId`. webOS ≤25: `NDL_MediaInit`, which asks SDL for the window; our
    binary exports `SDL_webOS*` interposers that hand NDL our window.
  - Load with `option.windowId` and `appId`. Events come back as the `webosMediaEvent` device event.
- **Before webOS 5:** no `NDL_MediaSetPlayer` (one global player).
  `NDL_MediaSetDisplayWindow(x,y,w,h,mode)` takes mode 1 (window) or 2 (full screen) and binds
  through ACB itself. webOS 1–2 have `NDL_MediaLoad(uri)`. webOS 1 has `NDL_MediaStop`, not
  `Unload`, and http/file only.
- Volume, mute and rate go through `luna://com.webos.media/setVolume|setAudioMute|setPlayRate` by
  `mediaId` (mediaAudio.js). `setVolume` needs `ease`: without it the TV answers ok and changes
  nothing. A reply proves nothing here: check by ear on a TV.
- A slot's NDL init is kept for the app's lifetime (Quit is unsafe), so video windows are pooled
  and never destroyed.

### TV checks of 2026-12-03 (LG OLED65C1, webOS 6.5.3, Mali-G51)
- Components screen (spinners, switches, shadows, gradients) as on the emulator, 60 fps; Modal
  holds focus, BACK → `onRequestClose`.
- Physical Magic Remote: arrows 82/81/80/79, OK 40 → 13, BACK 482 → 461 as on the emulator.
  Scancodes 484/485 come when the pointer appears/hides (not keys; ignored). With the pointer
  shown OK is a click: the dialog ignored it until f96a67f. This remote has no media or colour
  keys (the emulator's IR remote covers those).
- NetInfo: wifi with the SSID, internet reachable; `getStatus` gives no signal level.
- AsyncStorage: all checks; kept across a restart. Crash record: written, read at the next
  launch, removed. LogBox (dev) and the release error screen (Restart, Exit) with the remote.
- Relaunch with `contentTarget` in front and from the background (Home): `url` event, window
  raised, background → active; from the Recent list: relaunch `{"storeCaller":"home"}`.
- Screensaver: started 2 min after the last key on the idle app; held off through 4+ min of video.

## 7. Remaining tasks (suggested order)

**Agreed next (2026-12-04), from the review of github.com/webosbrew/react-native-webos (MIT; same
native approach on the TV's Qt5):**
- Community libraries: 28/29 `apps/tests`'s library checks pass on the TV. Only react-native-webview fails
  (no embeddable browser engine in a native webOS app). react-native-reanimated: **decided
  (2026-12-04) not to port its worklet runtime** (a second Hermes on the UI thread costs memory a
  TV doesn't have, and remote keys don't need gesture-speed animation); `compat/` implements its
  API on the JS thread instead. `{"only":"lottie"}` runs only matching checks. More Nitro libraries can follow MMKV's recipe in
  `packages/react-native-webos/modules` (a webOS platform file + modules.json).
- Firmware symbol check: done (scripts/check-symbols.py with libraries copied out of the Beanjar
  VMs by scripts/beanjar/firmware-libs.sh; FIRMWARE_LIBS= in release.sh). 2026-12-06: the runtimes
  and the four modules link on all 16 Beanjar firmware images (webOS 1 to 26).
- `Keyboard`: done (events and `dismiss()`, §6). The TV keyboard crash (SIGSEGV in LG's SDL, about
  1 launch in 5) is fixed by our own `text_model` client (§6, TV keyboard).
- `AccessibilityInfo` and fonts shipped by the app: done (§6). Audio Guidance: done (the focused
  view and alerts spoken; render/AudioGuidance.cpp, main.cpp; Beanjar webOS 3 and 6, webOS 1 has
  no TTS service; `{"test":"guidance"}` in apps/tests). `aria-live` on `Text` is passed on as
  `accessibilityLiveRegion` by `Libraries/Text/Text.webos.js` (React Native's Text drops it).
- Known limits, gathered for future work: `docs/limits.md`.
- Missing features (2026-12-05, in this order): react-native-svg, CSS `filter` (with `blur()`) and
  Android `elevation`, background size/position/repeat, native-stack transitions and headers,
  Reanimated layout animations, display-paced `requestAnimationFrame`, Lottie `colorFilters`
  (done). Remaining limits: `docs/limits.md`.
- `requestAnimationFrame` (main.cpp, `installAnimationFrames` / `runAnimationFrame`): React
  Native's is `setTimeout(0)`, so a JS animation loop ran every 2-3 ms (~350 a second). Ours is
  installed over it by the host's bindings (after RN's timers): callbacks wait in a JS queue, the
  UI loop posts one run of the queue a display frame (60 Hz grid, at user-blocking priority, one
  in flight, at least 14 ms after the last run started), all with one timestamp; none in the
  background. Short waits in the UI loop now poll in 1 ms sleeps: SDL's timed wait woke ~4 ms
  late (frames came 20 ms apart). Compat check `requestAnimationFrame (display-paced)`: 61 a
  second alone, 24-26 during the suite (long JS work), never closer than ~14 ms. webosbrew/react-native-webos (MIT)
  has `filter` as one composed 4x5 colour matrix (the Filter Effects spec's matrices: applied on
  the CPU to solid colours and gradient ramps, in the shader for images and text) plus a blur pass,
  and `elevation` as an ambient + key shadow whose offset grows with the view's height on screen
  (Android's light is at the top); both worth following. It has no SVG.


0. **Real-app readiness** (from the webos-native-app-kit survey, GPL-3.0: its findings only, no
   code): done so far the screensaver, AsyncStorage and the app lifecycle (§6). Next:
   - Lifecycle on the TV, and `Linking.openURL` / `openSettings` (written, not yet run).
   - The TV's own remote: done (§6, TV checks).
   - Remote playback keys to JS through `TVEventHandler`: done (§6).
   - AsyncStorage: DB8 keeps an app's data after uninstall (unlike Android/iOS). The kit tells a
     reinstall apart with a mode-1777 directory shipped in the ipk (writable by the jailed app,
     removed with it); not done. Check on the TV and other webOS versions (DB8 quotas, libhelpers
     on webOS 1–5).
   - Modal, ActivityIndicator, Switch: done (§6).
   - Shadows and gradients: done (§6); check on the TV's GPU.
   - Error screen, LogBox and crash records: done (§6).
   - NetInfo: done (§6).
   - Opening other apps: done (§6).
   - LG's App Self Checklist: BACK at the root exits (done). Soak test (20 min of navigation on
     the webOS 6 VM, `{"mem":true}`): the JS heap levels off at 28 MB within ~6 min, but native
     anonymous memory keeps growing ~1.2 MB/min (not qemu, not the image cache, not `[heap]`;
     new 1-2 MB anonymous mappings). **Not seen on the TV (2026-12-05):** `scripts/soak-tv.sh`
     (15 min of full-grid sweeps, the image budget full, so images evicted and fetched again)
     holds RSS at 201-209 MB, anonymous 47-58 MB, JS heap 24 MB, mappings falling 509 -> 332;
     20 min of short navigation: 120-126 MB. The VM growth is likely its emulated GL stack (its
     driver memory is anonymous memory in our process; on the TV it is GPU mappings); not
     proven. Still to do: a 1-hour soak with video playback, and a 1-1.5 GB TV.
   - **1-hour soak of `apps/tests`'s showcase (parked 2026-12-05):** `scripts/soak-tv.sh 60 /tmp/soak
     showcase`. The first try ran 30 min flat (RSS 190-208 MB, anonymous 42-49 MB) but is not
     valid: (a) after cycle 1 its ▲ presses no longer reached the hero, so "Play" opened a photo
     and only one video was ever loaded. Two focus
     bugs, fixed 2026-12-08 (that route opens the player every time on the webOS 6 VM; test:
     `{"test":"scroll-focus","still":true}`): candidates' positions were only refreshed by a mount, not by
     a scroll, and Left/Right at a row's end went to cards of rows above or below. (b) Keys from the dev FIFO don't reset the TV's
     screensaver timer (they never reach its input system), so outside video it showed the
     screensaver after ~2 min; have dev keys reset it as real ones do before the next run.

1. **Listen on the real TV** (needs a person in the room): launch with `{"cycle":true}`, open
   the player and listen for volume 0.3 at ~32 s, then mute at ~40 s. Everything else from the old
   TV checklist (replay, bidi, resizeMode, rate) was verified on 2026-12-03.
2. **`<Video>` gaps:**
   - Subtitles: done for sidecar WebVTT/SRT and HLS WebVTT renditions (below). Not done: cue
     positioning (`line:`, `position:`, `align:`), the TV's caption *style* settings (size,
     colours; only on/off and language are read), live HLS subtitle playlists (fetched once, so
     a live stream's new segments are missed), CEA-608/708 captions inside the video stream, and
     subtitle tracks muxed into MP4/MKV.
   - Audio track switching for HLS and on-demand DASH: done 2026-12-08 (`audioStreams.js`): the
     stream is loaded again at the same position, from a copy of its playlist with the chosen track
     only, served by the loopback `HttpsBridge`. VMs: started in German, HLS and DASH play it (webOS
     24); switched while playing, HLS does on webOS 24, other second loads stall after the playlist
     (HLS on 6, DASH on 24 and 26: see the VMs' one video per boot). **Untested on the TV.** Test:
     `{"test":"play","video":"https://storage.googleapis.com/shaka-demo-assets/angel-one-hls/hls.m3u8",
     "audioLanguageLater":"de"}` (or `audioLanguage`; DASH: `angel-one/dash.mpd`). Live DASH: not done.
     Progressive media switches; listen on the TV to confirm the switched track is heard
     (`{"video": <two-track mp4>, "audioLanguage": "de"}`).
   - `NDL_MediaSelectTrack` on webOS < 5 and on the VMs: looked up optionally, only tried on the TV.
   - DRM (started 2026-12-08, `Libraries/Components/Video/drm.js`): `source.drm`. PlayReady through
     `com.webos.service.drm` (client id in the load's `option.drm`), Widevine as LG's Flutter plugin
     (`option.drm` with the licence server). Licence headers go through `HttpsBridge`'s relay. VMs
     never ask for a licence (no keys): PlayReady's messages are accepted on webOS 6, both types end in
     "drm rights error" on 26, Widevine in 552 "Encrypted Content" on 6 (its player ignores the
     option). **PlayReady plays on the C1** (2026-12-08, seen and heard; `{"test":"drm-playready"}`); Widevine untested
     (`{"test":"drm-widevine"}`;
     `{"test":"drm-playready"}` is the Flutter port's PlayReady test stream (`~/Desktop/flutter-webos`, the same
     DRM client calls; its README says PlayReady plays). That port's Widevine route for old webOS (the
     TV's CDM called from the app) is research only, by its own README: not used here. Widevine is left
     for now (2026-12-08).
     Add a header to `drm` and each licence request is logged as `[https-bridge] licence request`).
   - `source.startPosition` and `source.headers` (2026-12-08): work on the VMs and the C1.
     Start
     position is a seek once loaded (as an audio switch's); LG's Flutter plugin instead loads with
     `option.transmission.playTime.start` (ms): to try on the TV, it may save the seek. Headers: the media
     comes through `HttpsBridge`'s `/p/<token>/` proxy, which rewrites manifests' URLs (`StreamUrls.cpp`,
     `npm run test:native`); HLS, DASH and MP4 checked on a PC with ffmpeg. It keeps curl handles, so connections, between
     requests: one per segment had the C1's player settle on 432p where it now reaches 4K.
     Test: `{"test":"play","startPosition":60000,"headers":{"X-Test":"1"}}`.
   - DASH on webOS 6 (the VM and the C1 alike): the player fails a whole stream that (1) offers VP9/Opus next to H.264/AAC (104),
     (2) has WebVTT in MP4 (`wvtt`: no GStreamer parser, 100; `angel-one/dash.mpd` has both), or (3) has an
     `indexRange` longer than its sidx (it adds the sidx's first_offset to the range's end: 204, 100;
     `exMPD_BIP_TC1.mpd`). For 1 and 2, Video.js loads an on-demand stream again without them
     (`streamWithoutUnsupported`). 3 plays with the range corrected by hand: not handled, rare.
     SegmentBase itself is fine.
   - Multiple simultaneous `<Video>` on webOS 5+ (slots exist; untested).
   - expo-file-system transfers (2026-12-08, `platform/FileTransfer.cpp`): streamed to and from files,
     progress, cancel, pause/resume (a `.part` in the cache, `If-Range`), multipart. Pass on every VM
     and the C1 (the Expo page's `download`, `download-pause` and `upload`).
   - `expo/fetch` (2026-12-08, `platform/HttpStream.cpp`, `compat/expo-modules/ExpoFetch.js`): passes on every
     VM and the C1 (the Expo page's `fetch-stream`).
3. **TextInput follow-ups** (multiline, `Alert.prompt`, caret and selection are done; demo:
   `{"screen":"input"}`):
   - The panel's ◁ ▷ buttons reach the app as 37/39 (checked); a USB keyboard is untested.
   - No drag-to-select with the Magic Remote, no copy/paste. Backspace deletes one code point
     (as phones do); Delete and the arrows step over whole clusters.
   - `Alert.prompt` 'login-password' has one (password) field.
4. **Performance and memory** (dev builds log a `[perf]` line every 5 s while drawing: render and
   swap ms, text layout, views culled, RSS, image textures, glyph-atlas fill). Done, on the C1
   home screen (8 rows × 24 cards): render 17–19 ms → 4.7 ms a frame, CPU 145% → 30%, RSS
   ~200 MB → ~95–135 MB, image textures 137 (79 MB) → 34–90 (16–45 MB):
   - Paragraph layouts are cached per Text view (state, width, scale); laying out every Text each
     frame was ~40% of the frame.
   - Views outside the clip (off screen, scrolled out) are culled with their subtree when they
     clip it or have none; images within a screen of the visible area are still requested
     (prefetch). Boxes with nothing to draw are skipped.
   - Image texture budget = RAM/32, 32–96 MB (81 MB on the C1).
   - Images are decoded at the size they are drawn (frame × transform zoom, +25% headroom,
     rounded to 64 px), area-averaged, and decoded again when later drawn bigger; `center` and
     `none` keep full size. `onLoad` still reports the file's size. 1280×720 posters on the
     home screen: 34 cards in 14 MB (~125 MB at full size).
   - Partial redraw (`GLPainter`): draw calls are recorded with their screen rect and a hash;
     the rects of calls added/removed/changed since the last frame are redrawn (scissored) into
     a retained 1920×1080 texture (8 MB), which is copied to the window; with no change nothing
     is presented. The C1's Mali-G51 EGL has neither buffer age nor swap-with-damage, so the
     window's own back buffer can't be updated in part. A full redraw cost ~9 ms of GPU time; the
     home screen idle now redraws <1% of the screen a frame (the LIVE dot), ~20% while moving
     focus. Checked: screenshots with and without match except the pulsing badge; video hole OK.
     Debug (dev builds; env var or a file of that name in `/tmp/rnwebos-dev/`):
     `RNW_FULL_REDRAW`, `RNW_SHOW_DAMAGE` (red outlines), `RNW_PRESERVED_WINDOW`.
   - JPEGs stb_image can't decode (v2.34, the latest, fails some progressive files with "bad
     huffman code", e.g. `https://picsum.photos/seed/4-3/480/270`) are decoded by the TV's own
     libjpeg, opened at runtime: `libjpeg.so.62` (jpeg6b ABI; libjpeg-turbo 2.0.0 on webOS 6.5),
     else `libjpeg.so.8`. `render/JpegDecoder*.cpp` compile `third_party/jpeg` (libjpeg-turbo 3.2
     headers, our `jconfig.h`) once per ABI; libjpeg's version/struct-size check turns a
     mismatch into an error. Uses libjpeg's 1/2–1/8 scaling toward the drawn size. Tested on the
     TV: that card shows; truncated files decode partially; no-image and CMYK files fail cleanly
     (stb_image decodes CMYK first anyway). On all 16 Beanjar VMs (test binary,
     `~/beanjar-lab/home/jpeg-matrix.sh`): webOS 1, 2, 3, 3.5 ship `libjpeg.so.8`, webOS 4 to 26
     `libjpeg.so.62`; every one gives the same results as the TV.
   - Frame-rate counter at the top right in dev builds: frames put on screen in the last second
     and their CPU ms (the frame that only updates it isn't counted). `RNW_HIDE_FPS` hides it.
   Measured on the C1 (home screen, per frame, glFinish timing since removed):

   | | full redraw | retained texture (default) | preserved window |
   |---|---|---|---|
   | GPU | 8.9 ms | 2.4–2.7 ms | 3.9–4.4 ms |
   | CPU walk + record | 1.8 ms | 2.0 ms | 1.9 ms |
   | CPU compare | – | 0.2 ms | 0.2 ms |
   | CPU replay (+ copy) | 2.1 ms | 1.1 ms (0.7 of it the copy) | 0.3 ms |

   - The retained path's floor is the full-screen copy: ~0.7 ms CPU (the driver submits the
     texture's pass when the window is bound) and most of the ~2.4 ms GPU.
   - `EGL_BUFFER_PRESERVED` works on the C1 (config has the preserved bit) and drops the copy
     and the 8 MB, but Mali reloads the whole previous frame into its tiles, so the GPU time goes
     up; it also made the retained path slower while set (2.4 → 3.4 ms), so it is only set when
     that path is chosen. Dev flag `RNW_PRESERVED_WINDOW` to try it on other GPUs (Mali-400 on
     webOS 3–4, where a texture copy may cost relatively more).
   - The walk (234 views, 367 glyphs, 86 draw calls after culling): ~0.75 ms of per-view setup
     (border metrics, transform, props), ~0.45 ms building glyph quads, the rest recording.
     Skipping unchanged subtrees would save at most ~1.5 ms a frame, and only while something
     animates (idle screens don't render). Not worth its complexity now; revisit if a real app's
     walk dominates (the `[perf]` line shows it).
   - Glyph atlas: one 1024² alpha texture, reset when full; 9% used by the home screen.
   - Try the same on a 1–1.5 GB TV and webOS 3–4 (the VMs aren't representative for timing).
5. **Developer Mode (ares) path:** done on a Beanjar webOS 6 VM with LG's official CLI (setup
   in §5). Found and fixed: `ares-shell`/`ares-pull`/`ares-log` are refused for the `tv` profile
   in @webos-tools/cli 3.x (`log-webos` now uses `ares-novacom --run`); `ares-setup-device -F` is
   JSON with `deviceinfo.ip` (`dev-webos` couldn't find the TV's address). Still to do: a real
   non-rooted TV, and Metro end to end through Developer Mode (`dev-webos` launched with
   devServer on the VM, but the VM can't reach this PC's Metro).
6. **Beanjar issues to report to its maintainer:** limits 1–2 in §5 above, with the logs. One is
   saved at `~/beanjar-lab/home/rnresults/lk-media-helper.log`.
7. Later:
   - Publish the npm packages (`react-native-webos`, `@react-native-webos/cli`, `/template`).
   - CI with the Beanjar matrix.
   - Accessibility (LG audio guidance).
   - A Skia backend behind the painter interface if vector drawing is needed.

## 8. Gotchas learned

- Remote keys from LG's input stack (Beanjar's IR remote on webOS 6 and 24) arrive with an SDL
  **scancode** in `RemoteKey::webosCode`, not a web key code: UP 82, DOWN 81, LEFT 80, RIGHT 79,
  OK 40 (keysym 13), BACK 482, Play 450, Pause 72, Stop 120, Rewind 452, Fast-forward 451,
  red/green/yellow/blue 486-489, channel up/down 480/481, Info 499 (the TV's own keys have keysym
  0). Until `webKeyCode()` the runtime read that field as a web key code, so OK (40) moved focus
  down and BACK (482) did nothing; only the dev key FIFO (web codes) had been tested. Number keys,
  LIST, CC, SAP, FAVORITES, GUIDE didn't reach the app on webOS 6.
- The application manager sends its messages ("relaunch", "close") to the app's **latest**
  `registerApp` subscription only. LG's SDL makes one; ours (after the first frame) replaces it,
  so the runtime must do SDL's part: raise the window on a relaunch (`SDLWindow::requestRaise`:
  SDL_RestoreWindow + SDL_RaiseWindow) and quit on "close". Without that, the app stayed behind
  Home after a relaunch and ignored `closeByAppId` until the system killed it.
- libhelpers' `HRegisterAppState(slot, cb)` / `HProcessAppState(a, b)` is a 10-slot broadcast
  of a state number (0 foreground, 3 background), without relaunch parameters.
- DB8 refuses the anonymous bus client ("db: permission denied"), and the app id's bus name is
  already taken by LG's SDL, so DB8 calls go through libhelpers' `HLunaServiceCall` (already
  loaded by SDL; the header is in `third_party/tv-native-apis`), which uses that registration.
  `LunaBus::app()`; `Luna.call` to `com.webos.service.db` takes this route too.
- With `SDL_VIDEO_ALLOW_SCREENSAVER` "0", LG's SDL 2.0.10 resets the screensaver timer for the
  app's whole life; `SDL_DisableScreenSaver()` later does nothing, so keep-awake calls
  `com.webos.service.nop/removeNopTimer` itself.
- stderr after `freopen` was fully buffered (errors appeared only at exit); now line-buffered.
- The first storage read on the hello home screen waited ~1 s: the JS thread was busy with the
  first render, not DB8 (40 ms). Read early or on a light first screen.

- **Never `addmatch` the `/com/webos/memory` signal from an app on webOS 3+**: on Beanjar webOS 26
  it crashes ls-hubd (`ls-hubd.service: Failed with result 'signal'`), the bus restarts and takes
  the app manager and the app with it. From a root shell, and on webOS 22–25, it is harmless.
- Filling RAM on a VM to test memory levels: the memory manager kills the `beanjar shell` session
  at low; run the squeeze detached inside the VM and read the results from a new session
  (`~/beanjar-lab/home/mem-app.sh`). Past critical it closes the foreground app, at "reboot" more.
- Apps run jailed (`/var/palm/jail/<id>`) as their own uid; writable: `/tmp` (cleared at reboot),
  the jail root (on `/var`, kept across reinstalls, reset on firmware updates) and, for Developer
  Mode / Homebrew installs, the app's own directory (`$HOME`; the installer keeps files it didn't
  install). Store installs (`/media/cryptofs`) are read-only.
- Libraries from node_modules built with our GCC miss headers other toolchains include for them
  (`<unordered_map>`, `<functional>`, `<algorithm>`): `-include` them per target, don't patch
  node_modules. CMake drops repeated flags: write `"SHELL:-include x"`. MMKV's `explicit_bzero`
  needs glibc 2.25: `modules/react-native-mmkv/glibc-compat.h`.
- Module libraries load `RTLD_LOCAL`; one that others link (Nitro's core) is found through
  `$ORIGIN` as a DT_NEEDED dependency, so all share one copy and one HybridObjectRegistry.
- `luna-send` on the TV needs a tty (`script -qc`) and BusyBox `timeout -t`.
- On webOS 7+, `fs.protected_fifos` stops root from writing an app's FIFO in `/tmp`, which is why
  the dev key FIFO lives in `/tmp/rnwebos-dev/`.
- webOS 1 passes launch params as the whole JSON argument with `nid` (no `parameters`/`appId`).
  The runtime handles both forms and falls back to `appinfo.json` for the app id.
- `pkill -f` matching its own shell kills the command. Use bracketed patterns or PIDs.
- Never link an unstable SONAME (curl `.so.4`/`.so.5`, FFmpeg, HarfBuzz). dlopen it.
- OpenSSL 1.0.x on webOS 1–5 needs app-installed thread locks (`CurlApi.cpp`).
- `SDL_webOSSetExportedWindow` ignores the source rect on the TV (keeps aspect). Use
  `SDL_webOSExportedSetCropRegion` for cover/stretch/clipping; `VideoPlane` does.
- `NDL_MediaSelectTrack("audio", i)` on an HLS stream returns ok, then the TV's pipeline usually
  stalls (buffering forever, or "playing" with a frozen frame). Tried on webOS 6.5: before play,
  while playing, paused around it, with a seek to un-stick it. Works for MP4 embedded tracks.
  `Video.js` reloads an HLS/DASH stream with the chosen track instead.
- The runtime logs only every 20th `currentTime` event: count them accordingly.
- TV keyboard: our own client of webOS's Wayland `text_model` (`platform/TextModel.cpp`), not
  LG's SDL. SDL_StartTextInput died about 1 launch in 5 with SIGSEGV in
  wl_proxy_marshal_constructor: LG's SDL reuses a stale text_model, and the compositor drops one
  once its panel closes (an activate on it is "invalid object" and ends the connection). The
  client binds text_model_factory and wl_seat on its own event queue (dispatched after SDL's pump
  read the socket) and makes a new text_model for each edit. Requests and events are looked up by
  name in the TV's own `libwayland-webos-client.so.1` tables: on webOS 6.5 the order differs from
  the NDK's `wayland-webos/text.xml` (set_enter_key_type is request 6, show_input_panel 11), and
  numbered by the NDK's file a hide became set_max_text_length and the compositor dropped the
  client. Panel text arrives as commit_string (-> SDL-style text input), its Backspace, Enter
  and ◁ ▷ as keysyms (-> web key codes 8, 13, 37, 39), its state as input_panel_state (up ->
  keyboardDidShow, down while editing -> the edit ends as with BACK). No start-up delay: 15 of 15
  launches with an autoFocus input showed the panel. LG's SDL keyboard is still used where the
  client can't start (no factory, seat or library) or with `RNW_SDL_KEYBOARD=1`. Test without
  hands: `tv.sh remote ok right ok back` presses keys on the remote's own input device, which
  reach the panel (the dev key FIFO doesn't); BACK there is key 412.
- Subtitles (`Video.js` + `Libraries/Components/Video/subtitles.js`, tests: `npm test`): NDL
  shows none and reports no HLS subtitle tracks, so the app fetches and parses them (an HLS
  rendition's segments from 5 s behind to 60 s ahead of the position) and draws the cues as
  <Text> children of the video surface (painted after its hole). The position comes from NDL's
  `currentTime` reports (every 0.2 s of media time), advanced by the clock in between. Each media
  event carries `at`, when the runtime got it (ms, Date.now()'s clock): JS often gets reports
  0.1–0.4 s late (busy JS thread; the hello app re-renders the screen on each), and timing from
  JS's arrival made cues jitter by that much; from `at` the estimate is within 4 ms of every
  next report on the C1. Test: `{"play":true,"video":"<bipbop master.m3u8>","textTrack":"en",
  "pauseAt":12.5}` (Apple's `img_bipbop_adv_example_ts`, one cue a second), or
  `{"play":true,"subtitles":"<url of .srt/.vtt>","textTrack":"en"}` for a sidecar file.
- Caret moves use the field's layout from its last paint, laid out again first if the text
  changed since (keys and text injected together arrive in one batch before a frame). Caret
  positions come from `TextLayout`: each glyph knows its source index (`PlacedGlyph::source`),
  each line its source range, trailing spaces and break (`caretPosition`, `caretStops`,
  `caretFromX`, `selectionSpans`). A final newline now ends with an empty line in the layout
  (measurement and caret); the old trailing-space trick in measurement is gone.
- Screenshots (`tv.sh shot`) are 1280 px wide for the 1920 px window: multiply by 1.5 for the
  key FIFO's `pointer X Y`.
- While an input is edited the whole UI is panned up (Android's adjustPan) so the input, or a
  tall multiline field's caret line, stays above the panel (top ~620 px of 1080).
- Mounting commands (focus, scrollTo) run after the same batch's mutations, so they reach views
  mounted in that batch (autoFocus used to be dropped as "unsupported").
- `package-webos` bundles before packaging. If you script around the CLI, bundle first, or you
  ship stale JS.
