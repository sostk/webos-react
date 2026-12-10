# react-native-webos-core

[![npm](https://img.shields.io/npm/v/react-native-webos-core?color=cb3837)](https://www.npmjs.com/package/react-native-webos-core)
[![MIT license](https://img.shields.io/badge/license-MIT-blue)](https://github.com/sostk/webos-react/blob/main/LICENSE)
![webOS 1 to 26](https://img.shields.io/badge/webOS-1%20%E2%80%93%2026-a50034)
![React Native 0.88](https://img.shields.io/badge/React%20Native-0.88-61dafb)

**Build native LG TV apps with React Native.** This package adds `webos` as a React Native platform,
next to `ios` and `android`. Your app compiles to Hermes bytecode, ships as a native LG app (`.ipk`)
and runs on React Native's own C++ core (Fabric, Yoga, TurboModules), drawn with OpenGL ES. There is
no WebView.

<img src="https://raw.githubusercontent.com/sostk/webos-react/main/docs/images/showcase.png" width="720" alt="A React Native app on an LG OLED TV">

- **Every LG TV since 2014**: one app for webOS 1 to webOS 26, tested on each release.
- **The React Native you know**: `View`, `Text`, `Image`, `FlatList`, `TextInput`, `Pressable`, `Modal`,
  `Animated` with the native driver, `fetch`, `WebSocket`, `Intl`, Fast Refresh.
- **Made for the remote**: D-pad focus, the Magic Remote, `TVFocusGuideView`, `useTVEventHandler`.
- **The TV's own video player**: HLS, DASH, MP4, subtitles, audio languages, PlayReady.
- **More formats**: MKV, Dolby Vision and DTS or TrueHD sound, with [`@react-native-webos/direct-player`](https://www.npmjs.com/package/@react-native-webos/direct-player).
- **Your libraries**: React Navigation, Reanimated, SVG, Lottie, MMKV, Expo packages and more.
- **No native toolchain**: the runtime comes prebuilt.

**Contents**: [Quick start](#quick-start) · [Existing app](#add-webos-to-an-existing-app) ·
[Example](#example) · [Video](#video) · [The remote](#the-remote) · [TV APIs](#tv-apis) ·
[Libraries](#libraries) · [Commands](#commands) · [Compatibility](#compatibility) · [Limits](#limits) ·
[Documentation](#documentation)

## Quick start

You need Node 20+ (macOS, Linux or Windows with WSL) and an LG TV on the same network.

**1. Connect your TV** (once). On the TV, sign in to LG's **Developer Mode** app (from the Content Store;
it takes a free [LG Developer](https://webostv.developer.lge.com) account) and turn on *Dev Mode Status*
and *Key Server*. Then, on your computer:

```sh
npm install -g @webos-tools/cli
ares-setup-device -a mytv -i "host=<TV-IP>" -i "port=9922" -i "username=prisoner"
ares-novacom --device mytv --getkey     # asks for the passphrase the Developer Mode app shows
```

A [rooted TV](https://github.com/sostk/webos-react/blob/main/docs/running-on-a-tv.md#a-rooted-tv) needs none of this.

**2. Create an app and run it:**

```sh
npx react-native-webos-core init MyTVApp --id com.example.mytvapp
cd MyTVApp && npm install
echo ares:mytv > .webos-device      # the TV (a rooted one: its IP address)
npm run webos                       # build, install and launch on the TV
```

**3. Live-reload while you edit:**

```sh
npm start                           # Metro
npm run webos:dev                   # the TV loads its JS from Metro
npm run webos:log                   # console.log and the runtime's log
```

Just looking? The [test app](https://github.com/sostk/webos-react/releases/tag/test-app-0.1.0) is an
`.ipk` with every feature and demo.

## Add webOS to an existing app

React Native **0.88** is required.

```sh
npm install react-native-webos-core
```

```js
// metro.config.js
const {getDefaultConfig, mergeConfig} = require('@react-native/metro-config');
const {withWebOS} = require('react-native-webos-core/metro');

module.exports = withWebOS(mergeConfig(getDefaultConfig(__dirname), {}));
```

Copy the template's [`webos/` folder](https://github.com/sostk/webos-react/tree/main/packages/%40react-native-webos/template/template/webos)
and set your app's id and title in `webos/appinfo.json`, register your root component as `App`, and run
`npx react-native run-webos`. The [guide](https://github.com/sostk/webos-react/blob/main/docs/getting-started.md#add-webos-to-an-existing-react-native-app)
also covers **Expo** (with Expo Router) and **react-native-tvos** apps.

## Example

```jsx
import {Pressable, Text, View} from 'react-native';
import {Video} from 'react-native-webos-core';

export default function App() {
  return (
    <View style={{flex: 1, padding: 48, backgroundColor: '#0b1016'}}>
      <Video source={{uri: 'https://example.com/trailer.m3u8'}} style={{width: 960, height: 540}} />
      <Pressable
        hasTVPreferredFocus
        onPress={() => console.log('OK pressed')}
        style={({focused}) => ({padding: 16, backgroundColor: focused ? '#4fc3f7' : '#1c2733'})}>
        <Text style={{color: 'white', fontSize: 28}}>Watch now</Text>
      </Pressable>
    </View>
  );
}
```

`Platform.OS` is `'webos'`, files named `*.webos.js` are picked for webOS, and the screen is 1920×1080
points on every TV.

## Video

`Video` plays on LG's media player, decoded by the TV's hardware, under your UI. Its props follow
react-native-video's.

```jsx
<Video
  source={{
    uri: 'https://example.com/movie/master.m3u8',
    startPosition: 60000,                          // ms
    headers: {Authorization: 'Bearer …'},
  }}
  style={{width: 1920, height: 1080}}
  selectedAudioTrack={{type: 'language', value: 'de'}}
  textTracks={[{title: 'English', language: 'en', type: 'text/vtt', uri: 'https://example.com/en.vtt'}]}
  onProgress={({currentTime}) => {}}
  onError={({error}) => {}}
/>
```

| | |
|---|---|
| **Formats** | HLS, DASH, Smooth Streaming, MP4, MOV (which codecs play is up to the TV) |
| **Subtitles** | WebVTT and SRT files, HLS renditions, in the viewer's own caption style |
| **Playback** | Seek, speed, volume, mute, repeat, `resizeMode`, audio languages |
| **DRM** | PlayReady (confirmed on webOS 6.5); Widevine is untested |

Video needs `"transparent": true` in `webos/appinfo.json`, and protected video also
`"drm.operation"` in its `requiredPermissions`. [All props](https://github.com/sostk/webos-react/blob/main/docs/api.md#video).

## The remote

Anything `Pressable`, or with `focusable`, takes focus; the D-pad moves it to the nearest view in that
direction. `hasTVPreferredFocus` picks the first one, and `TVFocusGuideView` and
`nextFocusUp/Down/Left/Right` shape the movement.

```jsx
import {TVFocusGuideView, useTVEventHandler} from 'react-native-webos-core';

useTVEventHandler(event => {
  if (event.eventType === 'playPause' && event.eventKeyAction === 0) togglePlayback();
});

<TVFocusGuideView autoFocus>{/* focus returns to the item focused last */}</TVFocusGuideView>
```

BACK goes to `BackHandler`, the Magic Remote points, clicks and scrolls, and a `TextInput` opens the TV's
keyboard. With the TV's Audio Guidance on, focused views are read out.

## TV APIs

| | |
|---|---|
| `Video` | The TV's media player |
| `TVFocusGuideView`, `useTVEventHandler`, `TVEventHandler`, `Keys` | Focus and remote keys |
| `Luna`, `useLunaSubscription` | webOS's system services |
| `getLaunchParams`, `addRelaunchListener` | Launch parameters and deep links |
| `launchApp`, `isAppInstalled` | Other apps |
| `useKeepAwake`, `activateKeepAwake`, `deactivateKeepAwake` | Hold off the screensaver |
| `addMemoryLevelListener`, `getPreviousCrash` | Low memory, and the last native crash |
| `isWebOS`, `webOSVersion` | What the app runs on |

All typed. [Reference](https://github.com/sostk/webos-react/blob/main/docs/api.md).

## Libraries

Pure-JS libraries work as they are. These have native code, and `withWebOS` gives them a webOS side with
no change to your imports:

| | |
|---|---|
| **Navigation** | React Navigation (native-stack, stack, bottom-tabs), Expo Router, react-native-screens |
| **Animation and graphics** | Reanimated 4 (on the JS thread), Gesture Handler, react-native-svg, Lottie, linear gradients |
| **Media** | react-native-video, expo-video, expo-audio, expo-image |
| **Storage** | MMKV, AsyncStorage, expo-sqlite, expo-file-system, expo-secure-store |
| **Lists and controls** | FlashList, picker, slider |
| **Device** | NetInfo, device-info, localize, safe-area-context, expo-device, expo-localization |

[The full list, with versions and notes](https://github.com/sostk/webos-react/blob/main/docs/libraries.md). Other native code can be added as
[native modules](https://github.com/sostk/webos-react/blob/main/docs/libraries.md#native-modules).

## Commands

| `npx react-native …` | |
|---|---|
| `run-webos` | Bundle, package, install and launch |
| `dev-webos` | Launch with the JS from Metro (Fast Refresh) |
| `log-webos` | The app's log |
| `package-webos --release` | The `.ipk` to submit to LG's store |

More in [`@react-native-webos/cli`](https://www.npmjs.com/package/@react-native-webos/cli).

## Compatibility

| | |
|---|---|
| **React Native** | 0.88 (Hermes, New Architecture) |
| **webOS** | 1, 2, 3, 3.5, 4, 4.5, 5, 6, 22, 23, 24, 25, 26 |
| **Your computer** | Node 20+, on macOS, Linux or Windows with WSL |

Every webOS release is tested on LG's own firmware in an emulator
([Beanjar](https://github.com/webosbrew/beanjar)), and webOS 6.5 on a real TV (OLED C1).
[Results](https://github.com/sostk/webos-react/blob/main/docs/compatibility.md).

## Limits

The project is young, and APIs may change before 1.0. The main limits:

- `WebView` needs [`@react-native-webos/webview`](https://github.com/sostk/webos-react/tree/main/packages/react-native-webos-webview), a small web engine drawn into the app, not a full browser.
- Reanimated runs on the JS thread, without worklets.
- `<Video>`: no captions from inside the video stream (CEA-608/708), or subtitle tracks inside MP4 or MKV (the direct player shows them).
- Expo: only the [packages listed](https://github.com/sostk/webos-react/blob/main/docs/libraries.md#expo); no Expo Go or `expo start`.

[All of them](https://github.com/sostk/webos-react/blob/main/docs/limits.md).

## Documentation

[Getting started](https://github.com/sostk/webos-react/blob/main/docs/getting-started.md) · [Running on a TV](https://github.com/sostk/webos-react/blob/main/docs/running-on-a-tv.md) ·
[APIs](https://github.com/sostk/webos-react/blob/main/docs/api.md) · [Libraries](https://github.com/sostk/webos-react/blob/main/docs/libraries.md) · [Compatibility](https://github.com/sostk/webos-react/blob/main/docs/compatibility.md) ·
[Limits](https://github.com/sostk/webos-react/blob/main/docs/limits.md) · [Architecture](https://github.com/sostk/webos-react/blob/main/docs/architecture.md) ·
[Changelog](https://github.com/sostk/webos-react/blob/main/CHANGELOG.md)

Something doesn't work? [Open an issue](https://github.com/sostk/webos-react/issues).

## License

[MIT](https://github.com/sostk/webos-react/blob/main/LICENSE). Bundled third-party code is listed in
`THIRD_PARTY_NOTICES.md`. Not affiliated with or endorsed by LG Electronics or Meta.
