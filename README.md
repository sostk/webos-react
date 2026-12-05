<h1 align="center">React Native for LG webOS</h1>

<p align="center">
  Build native LG TV apps with React Native: Hermes, Fabric and a GPU renderer, no browser.
</p>

<p align="center">
  <a href="https://www.npmjs.com/package/react-native-webos"><img alt="npm" src="https://img.shields.io/npm/v/react-native-webos?color=cb3837"></a>
  <a href="LICENSE"><img alt="MIT license" src="https://img.shields.io/badge/license-MIT-blue"></a>
  <img alt="webOS 1 to 26" src="https://img.shields.io/badge/webOS-1%20%E2%80%93%2026-a50034">
  <img alt="React Native 0.88" src="https://img.shields.io/badge/React%20Native-0.88-61dafb">
</p>

<p align="center"><img src="docs/images/showcase.png" width="720" alt="An app built with react-native-webos running on an LG OLED TV"></p>
<p align="center"><sub>apps/showcase on an LG OLED C1 (webOS 6.5). Still from <i>Tears of Steel</i> (CC BY 3.0, Blender Foundation, mango.blender.org); photos from Unsplash via Picsum.</sub></p>

`react-native-webos` adds **`webos`** as a React Native platform, next to `ios` and `android`. Your
app compiles to Hermes bytecode and ships as a native LG app (`.ipk`). On the TV it runs on React
Native's own C++ core (Fabric, Yoga, TurboModules), drawn with OpenGL ES. There is no WebView.

- **One app, one binary for every LG TV since 2014**: webOS 1 to webOS 26 (2026), tested on each
  release ([compatibility](docs/compatibility.md)).
- **The React Native you know**: `View`, `Text`, `Image`, `ScrollView`, `FlatList`, `TextInput`,
  `Pressable`, `Modal`, `Animated` with the native driver, `fetch`, `WebSocket`, `Intl`, Fast
  Refresh, LogBox.
- **Made for the remote**: D-pad spatial focus, Magic Remote pointer, `TVFocusGuideView`,
  `useTVEventHandler` and `BackHandler`, with react-native-tvos's API.
- **TV features**: video with subtitles and audio tracks, the TV's on-screen keyboard, the Luna
  service bus, app lifecycle and deep links, screensaver control.
- **Community libraries work**: React Navigation, Reanimated, Gesture Handler, react-native-svg,
  Lottie, MMKV, FlashList, AsyncStorage, NetInfo, and more ([list](docs/libraries.md)).

## Quick start

You need Node 20+ and an LG TV in [Developer Mode](docs/running-on-a-tv.md#developer-mode) (or a
rooted one) on your network.

```sh
npx react-native-webos init MyTVApp --id com.example.mytvapp
cd MyTVApp && npm install
echo ares:mytv > .webos-device      # the TV, as set up with LG's ares-setup-device
npm run webos                       # build, install and launch on the TV
```

Then live-reload while you edit:

```sh
npm start                           # Metro
npm run webos:dev                   # the TV loads its JS from Metro
```

```jsx
import {useState} from 'react';
import {Pressable, Text, View} from 'react-native';
import {useTVEventHandler, Video} from 'react-native-webos';

export default function App() {
  const [focused, setFocused] = useState(false);
  useTVEventHandler(e => e.eventType === 'playPause' && console.log('play/pause pressed'));
  return (
    <View style={{flex: 1, padding: 48, backgroundColor: '#0b1016'}}>
      <Video source={{uri: 'https://example.com/trailer.m3u8'}} style={{width: 960, height: 540}} />
      <Pressable
        hasTVPreferredFocus
        onFocus={() => setFocused(true)}
        onBlur={() => setFocused(false)}
        onPress={() => console.log('OK pressed')}
        style={{padding: 16, backgroundColor: focused ? '#4fc3f7' : '#1c2733'}}>
        <Text style={{color: 'white', fontSize: 28}}>Watch now</Text>
      </Pressable>
    </View>
  );
}
```

**[Read the getting started guide →](docs/getting-started.md)**

## Documentation

| | |
|---|---|
| [Getting started](docs/getting-started.md) | Create an app, or add webOS to an existing React Native app |
| [Running on a TV](docs/running-on-a-tv.md) | Developer Mode, rooted TVs, live reload, logs, release builds |
| [APIs](docs/api.md) | What React Native supports on webOS, and `react-native-webos`'s TV APIs |
| [Libraries](docs/libraries.md) | Community libraries that work, and writing native modules |
| [Compatibility](docs/compatibility.md) | Results on every webOS release |
| [Limits](docs/limits.md) | What doesn't work yet |
| [Architecture](docs/architecture.md) | How the runtime is built |
| [Contributing](CONTRIBUTING.md) | Building the runtime from source and testing changes |

## How it works

```
 your app (JS)  ─►  Metro --platform webos  ─►  Hermes bytecode  ─►  .ipk ("type": "native")
                                                                         │
 on the TV:  rnwebos runtime ── Hermes · Fabric · Yoga · TurboModules (React Native 0.88, unmodified)
                │
                ├─ GLES2 painter, FreeType + HarfBuzz text, spatial focus engine
                └─ the TV's own LG SDL2 window, NDL media player, Luna bus, ICU, libcurl
```

One runtime binary runs on every webOS release: it is linked against glibc 2.12 symbols with
a static C++ runtime, and finds the TV's libraries at run time. The
[architecture](docs/architecture.md) doc has the details.

## Packages

| Package | |
|---|---|
| [`react-native-webos`](packages/react-native-webos) | The platform: JS for `webos`, Metro support, the TV APIs and the native runtime |
| [`@react-native-webos/cli`](packages/@react-native-webos/cli) | `run-webos`, `dev-webos`, `log-webos`, `package-webos`, … and `init` |
| [`@react-native-webos/template`](packages/@react-native-webos/template) | The new-app template |

`apps/` has example apps: `showcase` (a complete TV app), `hello` (feature demos), `compat` (the
community-library test suite) and `player` (video).

## Status

The project is new and moving fast. Everything listed above is tested on a real LG TV (OLED C1,
webOS 6.5) and on emulated firmware of every webOS release
([Beanjar](https://github.com/webosbrew/beanjar)). APIs may still change before 1.0. See the
[limits](docs/limits.md) before you start a big app, and please
[open an issue](https://github.com/sostk/webos-react/issues) when something doesn't work.

## Acknowledgements

Built on [React Native](https://reactnative.dev) and [Hermes](https://github.com/facebook/hermes).
Thanks to the [webosbrew](https://www.webosbrew.org) community for the webOS toolchain, header
collections and [Beanjar](https://github.com/webosbrew/beanjar), which makes testing on every
webOS release possible.

React Native for LG webOS is not affiliated with or endorsed by LG Electronics or Meta. LG and webOS
are trademarks of LG Electronics.

## License

[MIT](LICENSE). Bundled third-party code: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
