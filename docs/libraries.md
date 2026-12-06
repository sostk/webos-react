# Libraries

Pure-JS libraries work as they are. Libraries with native code for iOS and Android need a webOS
side: for the ones below, `react-native-webos` provides it, and Metro picks it automatically when
you use `withWebOS` (no change to your imports). Each is tested on every webOS release by the
suite in [`apps/compat`](../apps/compat) ([results](compatibility.md)).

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
| [react-native-mmkv](https://github.com/mrousavy/react-native-mmkv) (+ Nitro Modules) | 4.3 | Native MMKV, encryption, all value types |
| [@shopify/flash-list](https://shopify.github.io/flash-list/) | 2.3 | |
| [@react-native-async-storage/async-storage](https://react-native-async-storage.github.io/async-storage/) | 3.1 (and 2.x) | Stored in the TV's DB8 database; needs `database.operation` in `requiredPermissions` |
| [@react-native-community/netinfo](https://github.com/react-native-netinfo/react-native-netinfo) | 12 | Ethernet / Wi-Fi state from the TV's connection manager |
| [react-native-safe-area-context](https://github.com/AppAndFlow/react-native-safe-area-context) | 5.11 | Insets are 0 (a TV has no notches) |
| [react-native-linear-gradient](https://github.com/react-native-linear-gradient/react-native-linear-gradient), [expo-linear-gradient](https://docs.expo.dev/versions/latest/sdk/linear-gradient/) | 2.8, 58 | |
| [react-native-device-info](https://github.com/react-native-device-info/react-native-device-info) | 15 | Model, webOS version, ids, memory, storage |
| [react-native-localize](https://github.com/zoontek/react-native-localize) | 3.8 | The TV's language, country, time zone, formats |

**Not available**: `react-native-webview` (a native webOS app has no browser engine to embed).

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
