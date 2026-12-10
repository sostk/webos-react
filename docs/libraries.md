# Libraries

Pure-JS libraries work as they are. Libraries with native code for iOS and Android need a webOS
side: for the ones below, `react-native-webos-core` provides it, and Metro picks it automatically when
you use `withWebOS` (no change to your imports). Each is tested on every webOS release by the
suite in [`apps/tests`](../apps/tests) ([results](compatibility.md)).

## Libraries with native code

| Library | Tested version | Notes |
|---|---|---|
| [React Navigation](https://reactnavigation.org): native-stack, stack, bottom-tabs | 7 | react-native-screens 4 runs on webOS: native-stack headers (titles, back button, search bar with a Cancel button), BACK pops screens, focus returns to where it was |
| [react-native-screens](https://github.com/software-mansion/react-native-screens) | 4.30 | |
| [react-native-reanimated](https://docs.swmansion.com/react-native-reanimated/) + react-native-worklets | 4.8 | Runs on the JS thread (no separate worklet runtime): shared values, `useAnimatedStyle`, `withTiming`/`withSpring`/`withDecay`/`withSequence`/…, entering/exiting/layout animations, shared element transitions between native-stack screens |
| [react-native-gesture-handler](https://docs.swmansion.com/react-native-gesture-handler/) | 3.5 | Tap and LongPress (OK on the remote, Magic Remote clicks); pan-style gestures never activate on a TV |
| [react-native-svg](https://github.com/software-mansion/react-native-svg) | 15.16 | Drawn by ThorVG: shapes, paths, text (bold, `textAnchor` across `TSpan`s, `TextPath`), gradients, patterns, masks, clip paths, filters (blur, drop shadows), `Image` (http(s), bundled, `data:`), `SvgXml`/`SvgUri`; elements take `onPress` and the D-pad's focus, and the Magic Remote presses their shape |
| [lottie-react-native](https://github.com/lottie-react-native/lottie-react-native) | 7.5 | Drawn by ThorVG; `progress`, `speed`, `loop`, `colorFilters`, play/pause/reset |
| [react-native-video](https://github.com/TheWidlarzGroup/react-native-video) | 6.20 | The TV's media player; see [`Video`](api.md#video) |
| [@react-native-picker/picker](https://github.com/react-native-picker/picker) | 2.13 | The selected label in a focusable box: OK and RIGHT choose the next item, LEFT the previous one (no drop-down list) |
| [@react-native-community/slider](https://github.com/callstack/react-native-slider) | 5.2 | Focus it, then LEFT / RIGHT step the value (`step`, else 1% of the range). No Magic Remote dragging, `vertical`, thumb images or step markers |
| [react-native-mmkv](https://github.com/mrousavy/react-native-mmkv) (+ Nitro Modules) | 4.3 | Native MMKV, encryption, all value types |
| [@shopify/flash-list](https://shopify.github.io/flash-list/) | 2.3 | |
| [@react-native-async-storage/async-storage](https://react-native-async-storage.github.io/async-storage/) | 3.1 (and 2.x) | Stored in the TV's DB8 database; needs `database.operation` in `requiredPermissions` |
| [@react-native-community/netinfo](https://github.com/react-native-netinfo/react-native-netinfo) | 12 | Ethernet / Wi-Fi state from the TV's connection manager |
| [react-native-safe-area-context](https://github.com/AppAndFlow/react-native-safe-area-context) | 5.11 | Insets are 0 (a TV has no notches) |
| [react-native-linear-gradient](https://github.com/react-native-linear-gradient/react-native-linear-gradient), [expo-linear-gradient](https://docs.expo.dev/versions/latest/sdk/linear-gradient/) | 2.8, 58 | |
| [react-native-device-info](https://github.com/react-native-device-info/react-native-device-info) | 15 | Model, webOS version, ids, memory, storage |
| [react-native-localize](https://github.com/zoontek/react-native-localize) | 3.8 | The TV's language, country, time zone, formats |
| [react-native-udp](https://github.com/tradle/react-native-udp) | 4.1 | `createSocket`, from the runtime's [UDP sockets](api.md#udp-sockets); messages are `Uint8Array`s readable as Buffers |

`react-native-webview` works with [`@react-native-webos/webview`](../packages/react-native-webos-webview)
installed next to it: imports of `react-native-webview` get it, and pages are drawn into the app by a
small web engine ([Lightwebview](https://github.com/sostk/Lightwebview)), driven by the remote. Its
README lists what it can't do yet.

## Expo

Expo apps (a bare React Native app using Expo packages, or one made with `create-expo-app`) run
with the webOS CLI in place of Expo's (`npx react-native run-webos`; `package.json`'s `main`, such
as `index.ts` or `expo-router/entry`, is the entry; setup in
[getting started](getting-started.md)). The default `create-expo-app` project runs with only that
setup added (its code unchanged).
`registerRootComponent`, `babel-preset-expo`, `app.json` and `.env`
files (`EXPO_PUBLIC_*`) work as they do on iOS and Android. Expo's native module system is not
there: `react-native-webos-core` provides the native side of the packages below under the names Expo
asks for, and each package's own JS runs unchanged. Tested on every webOS release
by [`apps/tests`](../apps/tests).

| Package | Tested version | Notes |
|---|---|---|
| expo (`registerRootComponent`, `EventEmitter`, `requireNativeModule`, …) | 58 | The global `fetch` stays React Native's; `expo/fetch` streams responses (`Response.body`), without `blob()` (unless the app has expo-blob) |
| expo-constants | 58 | `expoConfig` is the app's `app.json` (or `app.config.js`), packaged by the CLI; `executionEnvironment` is `bare` |
| expo-font, @expo/vector-icons | 58, 15 | Fonts load at run time (`useFonts`, `loadAsync`) |
| expo-asset | 58 | |
| expo-file-system (and `/legacy`) | 58 | `File`, `Directory`, `Paths`, file handles, downloads (progress, cancel, pause and resume) and uploads (binary, multipart). Documents and cache are in the app's data directory (they survive restarts and reinstalls). Not on a TV: file and folder pickers, previews, watching, digests, transfers that go on after the app closes |
| expo-localization | 58 | The TV's language, region, formats, time zone |
| expo-device | 58 | `deviceType` is `DeviceType.TV` |
| expo-application | 58 | From `appinfo.json` |
| expo-keep-awake | 58 | Holds off the screensaver (see [`useKeepAwake`](api.md)) |
| expo-image | 58 | `contentFit`, placeholders, `prefetch`; no blurhash or animated images |
| expo-video | 58 | `useVideoPlayer`, `createVideoPlayer`, `VideoView` on the TV's media player (as [`Video`](api.md#video): needs `"transparent": true` in `appinfo.json`): play, pause, seek, loop, volume, mute, rate, `contentFit`, subtitle and audio tracks, the player's events. `nativeControls` (the default) is the remote's media keys; no on-screen controls, fullscreen or picture in picture. The media loads once a `VideoView` shows the player, and only its first `VideoView` shows it |
| expo-audio | 58 | `useAudioPlayer`, `createAudioPlayer`, playlists on the TV's media player: play, pause, seek, loop, volume, mute, rate, status events; bundled files and URLs (which formats play is up to the TV). Pauses in the background unless `shouldPlayInBackground`. Before webOS 5 the TV has one media player: one sound or one video at a time. No recording (no microphone), lock-screen controls, audio sampling or source headers |
| expo-crypto | 58 | Digests by the TV's OpenSSL (SHA-1, SHA-256, SHA-384, SHA-512, MD5, MD4; not MD2), random bytes, `randomUUID`; AES-GCM (`aesEncryptAsync`, `aesDecryptAsync`, keys of 128, 192 or 256 bits) by the TV's OpenSSL |
| expo-secure-store | 58 | Values in a file in the app's private data directory, kept across restarts and updates; other apps can't read it, but it is not encrypted (webOS has no keychain for apps). No `requireAuthentication` |
| expo-sqlite | 58 | On the TV's own SQLite: 3.7.15 (webOS 1-2), 3.8.6 (3-3.5), 3.14.1 (4-4.5), 3.23.1 (5-6), 3.31.1 (22-23), 3.38.5 (24-25), 3.45.3 (26). The runtime adds the SQL functions a TV's version lacks: JSON (`json_extract`, `json_set`, `json_group_array`, …), math, `iif`, `concat`, `concat_ws`, `printf`/`format`, `unhex`, `octet_length`, `string_agg`; `serializeAsync`/`deserializeDatabaseAsync` where the TV's SQLite can't; and simple UPSERTs before SQLite 3.24 ([limits](limits.md)). The async and sync APIs, prepared statements, blobs, transactions, change listeners, backups, `SQLiteProvider` (with `assetSource`), `expo-sqlite/kv-store`. Databases go in `<documents>/SQLite`. No sessions |
| expo-blur | 58 | A tinted veil (no live blur of what's behind) |
| expo-linear-gradient | 58 | |
| expo-router | 58 | Tested with the default template (file-based routes, `NativeTabs`). `NativeTabs` is a TV tab bar: a row of tabs at the top that the D-pad moves along, OK selects |
| expo-linking | 58 | The URL the app is launched or relaunched with (its launch parameters' `contentTarget`, `target` or `url`) |
| expo-web-browser | 58 | `openBrowserAsync` opens the TV's web browser; no auth sessions |
| expo-symbols | 58 | Material Symbols (the `android` / `web` names) |
| expo-system-ui, expo-splash-screen | 58 | Accepted (the runtime shows the app's first frame directly) |
| expo-status-bar, expo-haptics, expo-screen-orientation | 58 | Accepted and do nothing (a TV has no status bar, no vibration, is always landscape) |

Other Expo packages with native code fail with Expo's usual error that their native module is
missing, as in an app built without them. expo-av (last released for SDK 54) is not supported: use
expo-video.

## Pure JS, tested

axios, @tanstack/react-query, zustand, immer, lodash, date-fns, dayjs, i18next + react-i18next
(with `Intl` from the TV's ICU), uuid (with `crypto.getRandomValues`).

## A library that isn't listed

A library whose native side isn't covered fails the way it would on a platform it doesn't
support: usually an error that its native module is missing. Options:

- Look for a JS-only alternative, or render a `Platform.OS === 'webos'` fallback.
- Write its webOS side as a native module (below), and consider contributing it.
- [Open an issue](https://github.com/sostk/webos-react/issues) with the library's name.

## Native modules

Native code for webOS is a shared library holding TurboModules, built with the SDK in
[`packages/react-native-webos/sdk`](../packages/react-native-webos/sdk) and webosbrew's free
toolchain. An app puts it in `webos/modules/` (a library: in its own `webos/modules/`); the CLI
packages it, and the runtime loads it at start. JS reaches it with
`TurboModuleRegistry.get('Name')`, as on Android and iOS. The [SDK's README](../packages/react-native-webos/sdk/README.md)
has a complete example.
