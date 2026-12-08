# react-native-webos-core

**React Native for LG webOS TVs.** Adds `webos` as a React Native platform: your app compiles to
Hermes bytecode and runs natively on the TV, on React Native's own C++ core (Fabric, Yoga,
TurboModules) with an OpenGL ES renderer. No WebView. One app runs on every LG TV from webOS 1
(2014) to webOS 26.

<img src="https://raw.githubusercontent.com/sostk/webos-react/main/docs/images/showcase.png" width="640" alt="A react-native-webos app on an LG OLED TV">

## Start

```sh
npx react-native-webos-core init MyTVApp --id com.example.mytvapp
cd MyTVApp && npm install
echo ares:mytv > .webos-device     # a TV in Developer Mode (or a rooted TV's IP)
npm run webos
```

To add webOS to an existing React Native 0.88 app: `npm install react-native-webos-core`, wrap your
Metro config with `withWebOS` (`require('react-native-webos-core/metro')`), and add a `webos/` folder
([guide](https://github.com/sostk/webos-react/blob/main/docs/getting-started.md#add-webos-to-an-existing-react-native-app)).

## What's in this package

- The `webos` platform for Metro, and webOS versions of React Native's per-platform modules.
- The TV APIs:

  ```js
  import {
    Video,                       // the TV's media player: HLS/MP4, subtitles, audio tracks
    TVFocusGuideView,            // react-native-tvos's focus guide
    useTVEventHandler,           // remote keys: play, pause, colours, channel, …
    Luna, useLunaSubscription,   // webOS system services
    getLaunchParams, addRelaunchListener, launchApp, useKeepAwake,
  } from 'react-native-webos-core';
  ```

- webOS sides for community libraries (React Navigation, Reanimated, Gesture Handler, SVG, Lottie,
  MMKV, video, AsyncStorage, NetInfo, …), picked automatically by Metro.
- The native runtime (`runtime/rnwebos`), prebuilt: no native toolchain needed to build apps.
- The React Native CLI commands `run-webos`, `dev-webos`, `log-webos`, `package-webos`, … (from
  [`@react-native-webos/cli`](https://www.npmjs.com/package/@react-native-webos/cli)).

## Documentation

[Getting started](https://github.com/sostk/webos-react/blob/main/docs/getting-started.md) ·
[Running on a TV](https://github.com/sostk/webos-react/blob/main/docs/running-on-a-tv.md) ·
[APIs](https://github.com/sostk/webos-react/blob/main/docs/api.md) ·
[Libraries](https://github.com/sostk/webos-react/blob/main/docs/libraries.md) ·
[Compatibility](https://github.com/sostk/webos-react/blob/main/docs/compatibility.md) ·
[Limits](https://github.com/sostk/webos-react/blob/main/docs/limits.md)

Not affiliated with LG Electronics or Meta. MIT licensed; bundled third-party code is listed in
`THIRD_PARTY_NOTICES.md`.
