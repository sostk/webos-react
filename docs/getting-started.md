# Getting started

## What you need

- **Node.js 20 or newer** on your computer (macOS, Linux or Windows with WSL).
- **An LG TV** (any webOS release, 2014 onwards) on the same network, either in
  [Developer Mode](running-on-a-tv.md#developer-mode) (any TV, no changes to it) or
  [rooted](running-on-a-tv.md#a-rooted-tv) (webosbrew).
- For Developer Mode, **LG's CLI**: `npm install -g @webos-tools/cli`.

You don't need LG's SDK, a C++ toolchain or Android Studio: the native runtime comes prebuilt in
the `react-native-webos-core` package.

## Create an app

```sh
npx react-native-webos-core init MyTVApp --id com.example.mytvapp
cd MyTVApp && npm install
```

`--id` is the app's webOS id (reverse domain, lower case). The new project is a normal React
Native project with a `webos/` folder:

```
MyTVApp/
  App.js, index.js          your app
  metro.config.js           withWebOS(...): adds the webos platform to Metro
  webos/
    appinfo.json            the webOS app manifest: id, title, version, icons, permissions
    icon.png                80×80 launcher icon
    largeIcon.png           130×130 launcher icon
```

## Run it on your TV

Tell the project which TV to use (a `.webos-device` file, or `--ares`/`--device` on each command):

```sh
echo ares:mytv > .webos-device      # Developer Mode, the device name from ares-setup-device
# or
echo 192.168.1.20 > .webos-device   # a rooted TV, by its address
```

Then build, install and launch:

```sh
npm run webos
```

This bundles your JS for `webos`, compiles it to Hermes bytecode, packages an `.ipk` with the
runtime, installs it and starts it. The app appears in the TV's launcher too.

## Develop with live reload

```sh
npm start              # Metro, listening on your network
npm run webos:dev      # starts the app on the TV, loading its JS from Metro
```

Edits show up on the TV straight away (Fast Refresh); errors appear in LogBox on the TV. Your
`console.log` output and the runtime's log:

```sh
npm run webos:log
```

## Build for release

```sh
npx react-native package-webos --release
```

writes `build/webos/<id>_<version>_arm.ipk`, with production JS and the release runtime (no
developer hooks). That file is what you submit to the LG Content Store, or install with
`npx react-native install-webos`.

## Add webOS to an existing React Native app

```sh
npm install react-native-webos-core
```

1. Use `withWebOS` in `metro.config.js`:

   ```js
   const {getDefaultConfig, mergeConfig} = require('@react-native/metro-config');
   const {withWebOS} = require('react-native-webos-core/metro');

   module.exports = withWebOS(mergeConfig(getDefaultConfig(__dirname), {}));
   ```

2. Copy `webos/` from the
   [template](../packages/@react-native-webos/template/template/webos) and set your app's id,
   title and icons in `webos/appinfo.json`. Keep `"type": "native"` and `"main": "rnwebos"`
   (and `"transparent": true`, for video).

3. Register your root component under the name `App`, as the template's `index.js` does:
   `AppRegistry.registerComponent('App', () => App)`.

4. Run `npx react-native run-webos`.

**An Expo app** (from `create-expo-app`, with or without Expo Router) also needs the React Native
CLI, since Expo's CLI builds only for iOS, Android and the web:

```sh
npm install react-native-webos-core
npm install --save-dev @react-native-webos/cli @react-native-community/cli @react-native/community-cli-plugin @react-native/metro-config
```

Keep Expo's Metro config and wrap it:

```js
// metro.config.js
const {getDefaultConfig} = require('expo/metro-config');
const {withWebOS} = require('react-native-webos-core/metro');

module.exports = withWebOS(getDefaultConfig(__dirname));
```

Copy `webos/` as in step 2; skip step 3 (`registerRootComponent` and Expo Router's entry work as
they are). `withWebOS` does what Expo's CLI does when it bundles: it loads `.env` files, resolves
`tsconfig.json` path aliases (`@/…`) and finds Expo Router's routes (`src/app` or `app`). See
[libraries](libraries.md#expo) for the Expo packages that work.

**An app on [react-native-tvos](https://github.com/react-native-tvos/react-native-tvos)** (an
Android TV / Apple TV app that installs it as `react-native`, such as Expo's `with-router-tv`
example) takes the same steps, with a react-native-tvos 0.88 release
(`"react-native": "npm:react-native-tvos@0.88.1-0"`). Its TV code runs unchanged: `Pressable` and
the `Touchable`s get focus, blur and press events (`onPressIn`, `onPressOut`, `onPress`),
`useTVEventHandler` gets the remote's keys, and `TVFocusGuideView`,
`ref.requestTVFocus()`, `hasTVPreferredFocus` and `nextFocus*` steer focus. `TVEventControl` does
nothing (BACK always goes to `BackHandler`). Use `Platform.OS === 'webos'` for webOS-only code;
`Platform.isTV` is true.

React Native **0.88** is required: the runtime is built from the same React Native release your
JS uses.

## Designing for a TV

- **Everything is reached with the remote.** Anything `Pressable`/`Touchable`, or with
  `focusable`, takes focus; the D-pad moves it to the nearest focusable view in that direction.
  Show focus clearly (`Pressable`'s `style={({focused}) => ...}`, or `onFocus`/`onBlur`), and
  pick the first focus with `hasTVPreferredFocus`.
  Shape the movement with [`TVFocusGuideView`](api.md#tvfocusguideview) and
  `nextFocusUp/Down/Left/Right`.
- **BACK** goes to `BackHandler`. When nothing handles it, the app closes (React Navigation pops
  its screens first).
- **The screen is 1920×1080 points** on every TV (`Dimensions`), whatever the panel's
  resolution. Keep important content away from the edges.
- **Text input** opens the TV's on-screen keyboard; prefer lists and buttons where you can.
- The Magic Remote is a pointer: hovering focuses, clicking presses, the wheel scrolls.

## Next

- [Running on a TV](running-on-a-tv.md): Developer Mode in detail, rooted TVs, every CLI command.
- [APIs](api.md): what's supported, and the TV APIs (video, remote keys, Luna, lifecycle).
- [Libraries](libraries.md): React Navigation, Reanimated, SVG, Lottie, storage, …
- Example apps in [`apps/`](../apps): `showcase` is a complete TV app.
