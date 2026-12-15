# Changelog

All notable changes to the published packages (`react-native-webos-core`, `@react-native-webos/cli`,
`@react-native-webos/template`). The project follows [semantic versioning](https://semver.org);
before 1.0, a minor version may change APIs.

## Unreleased

- `WebView` takes `blockedUrls` (from `@react-native-webos/webview`): requests whose URL matches are not made.

## 0.2.2

- `package-webos` writes the `.ipk`'s tar entries with bare names (`control`, `usr/palm/...`), not `./control`. The
  webOS Homebrew repository's checker looks for `control` and rejected packages with the `./` prefix.

## 0.2.1

- AsyncStorage works on webOS 1 and 2: their DB8 is `com.palm.db` (`com.webos.service.db` came with
  webOS 3), so apps there lost what they saved on every launch.
- `<Image>`: what is on screen is no longer freed to keep under the texture budget (it loaded again,
  in a loop); the budget is right on TVs with 4 GB of RAM or more (they got the 32 MB minimum).
- WebView: images under an element's opacity are drawn with it; failed requests are in the log
  (status, and the URL without its query).

## 0.2.0

- react-native-webview: web pages with `@react-native-webos/webview`, which the CLI adds in its place.
  They are drawn in the app by a small web engine (Lightwebview): links, forms with the TV's keyboard,
  the remote, cookies, `injectedJavaScript`, `postMessage`. Their `<video>` and `<audio>` play on the
  TV's players, and MediaSource plays with `@react-native-webos/direct-player`.
- Native modules may export `rnw_media_source_player` beside `rnw_native_modules` (the SDK's
  `MediaSourcePlayer.h`).
- UDP sockets: `dgram` (Node's API) in `react-native-webos-core`, and `react-native-udp` swapped in
  for it, for LAN discovery and Wake-on-LAN.
- `<Image>` loads `data:` URIs (base64 or percent-encoded), as on iOS and Android.
- `<Video>`: `subtitleDelay` shifts the subtitles in time; `subtitleStyle` takes `fontWeight`, and
  `edge` (an outline, drop shadow, raised or depressed text) as the TV's caption style does.
- Focus: a list focused in the frame it first appears (a `<Modal>`'s list, with `hasTVPreferredFocus`)
  no longer opens scrolled one row down, hiding its first item.
- `<Video>`: `onProgress` also gives `playableDuration` (how far the TV's player has loaded) and
  `seekableDuration`.
- react-native-svg: `Image` also draws WebP, GIF (the first frame) and SVG images.
- Magic Remote: a click on a `TextInput` opens the TV's keyboard, as OK does; an arrow key hides
  the pointer, as elsewhere on the TV (webOS 3 and later).
- `aria-live` on `Text` is followed by Audio Guidance, as on a `View`.
- lottie-react-native: `.lottie` files play (their first animation, with its images). Add
  `'lottie'` to Metro's `assetExts`, as lottie-react-native asks on every platform.
- lottie-react-native: image files are drawn, from `imageAssetsFolder` (a folder in the app's
  `webos/`) or beside the animation's file.
- Cookies: `fetch`, `XMLHttpRequest`, `expo/fetch`, file downloads and video share one cookie jar,
  kept across launches (cookies with an expiry), as on Android; `Networking.clearCookies` empties it.
- expo-crypto: AES-GCM (`aesEncryptAsync`, `aesDecryptAsync`, `AESEncryptionKey`, `AESSealedData`),
  by the TV's OpenSSL.

## 0.1.2

- New apps: video shows (`"transparent": true` in the template's `appinfo.json`). In an app made with 0.1.1,
  add it to `webos/appinfo.json`.
- A full README for each package.

## 0.1.1

The first public release. (0.1.0 was not: npm refused the main package's first name, `react-native-webos`.)

- **Platform**: `webos` for React Native 0.88 (Metro, `Platform.OS`, `*.webos.js`), Hermes V1,
  Fabric, Yoga and TurboModules running natively on the TV; one runtime binary for webOS 1–26.
- **Rendering**: views, text (FreeType, HarfBuzz, bidi, `textShadow*`), images, shadows, `elevation`,
  gradients, `filter` (with `drop-shadow()` in the shape of what a view draws), partial redraw.
- **TV**: D-pad focus (with `Pressable`'s `focused` state), Magic Remote, `TVFocusGuideView`,
  remote key events, `BackHandler`, the TV's on-screen keyboard, `Alert` and `Alert.prompt`, app
  lifecycle and deep links, screensaver control, memory pressure; Audio Guidance (the focused view,
  alerts and live regions spoken by the TV).
- **Video**: the TV's media player (HLS, DASH, Smooth Streaming, MP4, MOV), subtitles (WebVTT, SRT, HLS
  renditions; the TV's caption style), audio tracks and languages, a start position, request headers,
  PlayReady (Widevine: untested).
- **Networking**: `fetch`, `WebSocket`, streamed responses (`expo/fetch`), downloads and uploads with
  progress, cancel and pause (expo-file-system).
- **Expo**: apps made with `create-expo-app`, Expo Router, and 20+ Expo packages, among them
  expo-video, expo-audio, expo-sqlite, expo-file-system, expo-image, expo-crypto, expo-secure-store.
- **Libraries**: React Navigation (native-stack, stack, bottom-tabs), Reanimated 4, Gesture
  Handler, react-native-svg, Lottie, react-native-video, MMKV, FlashList, AsyncStorage, NetInfo,
  device-info, localize, safe-area-context, linear gradients, picker, slider; third-party native modules (SDK).
- **CLI**: `init`, `run-webos`, `dev-webos` (Fast Refresh), `log-webos`, `bundle-webos`,
  `package-webos`, `install-webos`; Developer Mode and rooted TVs.
