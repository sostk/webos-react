# APIs

## React Native on webOS

`Platform.OS` is `'webos'` and `Platform.isTV` is `true`. Files named `*.webos.js` are picked for
webOS, as `*.android.js` and `*.ios.js` are on phones.

| | Supported |
|---|---|
| **Components** | `View`, `Text` (nested spans, `numberOfLines`, bidi text), `Image` (http(s), file, `resizeMode`, rounded), `ScrollView`, `FlatList`, `TextInput` (single and multi-line, caret and selection, the TV keyboard), `Pressable`, `Touchable*`, `Modal`, `ActivityIndicator`, `Switch`, and the components React Native builds from these in JS |
| **Styles** | Flexbox (Yoga), borders and per-corner radii, opacity, transforms, `overflow`, `boxShadow`, iOS shadow props, Android `elevation`, `filter` (colour functions, `blur()`, `drop-shadow()`), `textShadow*` (Text and TextInput), `backgroundImage` gradients (linear, radial; `backgroundSize`, `backgroundPosition`, `backgroundRepeat`), `fontFamily` with the TV's and your own fonts (and Android's generic families: `serif`, `monospace`, `serif-monospace`, `casual`, `cursive`, `sans-serif-smallcaps`, `sans-serif-condensed`) |
| **Animation** | `Animated` (with `useNativeDriver`), `requestAnimationFrame` paced by the display |
| **APIs** | `fetch`, `XMLHttpRequest`, `WebSocket`, `Alert` (and `Alert.prompt`), `AppState`, `BackHandler`, `Linking` (deep links from launch parameters), `Keyboard`, `AccessibilityInfo`, `Dimensions`/`useWindowDimensions` (1920×1080), `PixelRatio`, `Intl` (on the TV's ICU), `crypto.getRandomValues`, `LogBox`, `Appearance`/`useColorScheme` (`'dark'`, the TV's UI; `Appearance.setColorScheme` overrides it) |
| **Remote** | D-pad focus on every focusable view, `hasTVPreferredFocus`, `nextFocusUp/Down/Left/Right`, `onFocus`/`onBlur`, `Pressable`'s `focused` state (`style` and `children` functions, as on react-native-tvos), Magic Remote pointer, click and wheel. Apps on react-native-tvos keep its TV APIs ([getting started](getting-started.md)) |

**Audio Guidance.** While the TV's Audio Guidance is on (Settings > Accessibility), the TV says
what takes focus, as in LG's own apps: the views it names in `accessibilityLabelledBy` /
`aria-labelledby` (by `nativeID`), the view's `accessibilityLabel` (else the text inside it,
leaving out `accessibilityElementsHidden` / `aria-hidden` views), its `accessibilityValue`, role
(`role` or `accessibilityRole`: "button", "checkbox", "tab", ...), state (`accessibilityState`:
disabled, selected, checked, expanded, busy) and `accessibilityHint`. A change of state while it
has focus is said ("checked"), else a change of its text or value ("Pause", "8 of 10"), and an `Alert` is read out with its focused button. A live region
(`accessibilityLiveRegion` or `aria-live`, `"polite"` or `"assertive"`) is said when its text
changes, wherever focus is: "Loading…", "Loaded 12 items"; polite waits for what is being said,
assertive interrupts it.
`AccessibilityInfo.isScreenReaderEnabled()` tells if it is on, and `announceForAccessibility`
speaks through the same voice.

`WebView` comes in a package of its own, [`@react-native-webos/webview`](../packages/react-native-webos-webview)
(a small web engine drawn into the app; see [libraries](libraries.md)). Not available: Android- or iOS-only modules
(`PermissionsAndroid`, `ActionSheetIOS`, …). The [limits](limits.md) list the rest.

## react-native-webos

```js
import {Video, TVFocusGuideView, useTVEventHandler, Luna} from 'react-native-webos-core';
```

Everything below is also typed (`index.d.ts`).

### Video

LG's own media player (NDL), drawn on the TV's video plane under your UI: MP4, MOV and HLS,
decoded by the TV's hardware. Its props follow
[react-native-video](https://github.com/TheWidlarzGroup/react-native-video), which is also
available under its own name (see [libraries](libraries.md)).

```jsx
const ref = useRef(null);
<Video
  ref={ref}
  source={{uri: 'https://example.com/movie/master.m3u8'}}
  style={{width: 1920, height: 1080}}
  resizeMode="contain"
  textTracks={[{title: 'English', language: 'en', type: 'text/vtt', uri: 'https://example.com/en.vtt'}]}
  selectedTextTrack={{type: 'system'}}
  onLoad={({duration, audioTracks}) => {}}
  onProgress={({currentTime}) => {}}
  onEnd={() => {}}
  onError={({error}) => {}}
/>;
ref.current.seek(30);
```

| Prop | |
|---|---|
| `source` | `{uri, startPosition, headers, drm}`. `startPosition`: ms, where playback starts. `headers`: sent with the media's requests (its playlists, segments and keys; also to other hosts a playlist names). `drm`: protected video, `{type: 'playready' \| 'widevine', licenseServer, headers, customData}` (PlayReady plays on webOS 6.5; Widevine is untested, and doesn't work on older TVs; needs `"drm.operation"` in `requiredPermissions`) |
| `paused`, `repeat`, `rate`, `volume` (0–1), `muted` | Playback |
| `resizeMode` | `contain` (default), `cover`, `stretch` |
| `selectedAudioTrack` | `{type: 'index' \| 'language' \| 'title', value}` (progressive media, HLS, on-demand DASH; a stream is reloaded at the same position, with a short gap) |
| `textTracks` | Sidecar WebVTT or SRT files; an HLS stream's WebVTT renditions are added after them (a live stream's are refreshed as it grows). WebVTT cue settings (`line`, `position`, `size`, `align`) and SRT `{\anN}` place cues |
| `selectedTextTrack` | `{type: 'system'}` (default: the TV's caption setting), `'disabled'`, `'index'`, `'language'`, `'title'` |
| `subtitleStyle` | Font size and weight, colours, position of the subtitles; over the TV's own caption style (size, text and background colour, edges), when the user set one; `textShadowColor`/`Offset`/`Radius` replace its edge, as does `edge: {type: 'uniform' \| 'drop_shadow' \| 'raised' \| 'depressed', color}` (`uniform`: an outline) |
| `subtitleDelay` | ms the subtitles are shown later (earlier if negative), for a subtitle file out of step with the video |
| `loadTimeout` | ms before `onError` with `'timeout'` (default 30000) |
| `onProgress` | `{currentTime, duration, playableDuration, seekableDuration}` in seconds; `playableDuration`: how far the TV's player has loaded |
| `onLoad`, `onSeek`, `onEnd`, `onError`, `onBuffer`, `onTextTracks`, `onTextTrackDataChanged` | Events |
| Ref: `seek(seconds)`, `play()`, `pause()` | |

The app's `appinfo.json` needs `"transparent": true`: the video plays under the UI. The TV's screensaver
is held off while a video plays.

### TVFocusGuideView

[react-native-tvos](https://github.com/react-native-tvos/react-native-tvos)'s focus guide: steers
the remote's focus into, around and out of a region.

```jsx
<TVFocusGuideView autoFocus trapFocusLeft destinations={[firstItemRef]}>
  {/* a row of items */}
</TVFocusGuideView>
```

| Prop | |
|---|---|
| `destinations` | Where focus goes on entering (refs; the first that can take focus) |
| `autoFocus` | Entering, focus returns to the child focused last |
| `trapFocusUp/Down/Left/Right` | Focus can't leave in that direction |
| `focusable={false}` | Nothing inside can take focus |
| Ref: `setDestinations(destinations)` | |

### Remote keys

```js
useTVEventHandler(event => {
  // event.eventType: 'up' | 'down' | 'left' | 'right' | 'select' | 'play' | 'pause' | 'playPause' |
  //   'stop' | 'rewind' | 'fastForward' | 'next' | 'previous' | 'red' | 'green' | 'yellow' |
  //   'blue' | 'channelUp' | 'channelDown' | 'info'
  // event.eventKeyAction: 0 pressed, 1 released
});
```

Also `TVEventHandler.addListener(listener)` and `LegacyTVEventHandler`, with react-native-tvos's
names. `Keys` has the web key codes (`Keys.BACK`, `Keys.RED`, …). BACK goes to `BackHandler`.

### Luna service bus

webOS's system services. Which services an app may call depends on its `requiredPermissions`.

```js
const info = await Luna.call('luna://com.webos.service.tv.systemproperty/getSystemInfo', {keys: ['modelName']});

const stop = Luna.subscribe('luna://com.webos.service.connectionmanager/getStatus', {}, status => {});
stop();

// in a component: the latest reply, re-rendering on each
const status = useLunaSubscription('luna://com.webos.service.connectionmanager/getStatus');
```

### UDP sockets

Node's [dgram](https://nodejs.org/api/dgram.html) API, for finding devices on the LAN (a broadcast
and the answers to it), Wake-on-LAN, SSDP. Also what `react-native-udp` gives (see
[libraries](libraries.md)).

```js
import {dgram} from 'react-native-webos-core';

const socket = dgram.createSocket('udp4');
socket.on('message', (msg, rinfo) => console.log(msg.toString(), rinfo.address, rinfo.port));
socket.bind(() => {
  socket.setBroadcast(true);
  socket.send('who is JellyfinServer?', 7359, '255.255.255.255');
});
socket.close();
```

`bind`, `send` (a string, bytes or a list of them; binds to a free port first when not bound),
`address`, `setBroadcast`, `setTTL`, `setMulticastTTL`, `addMembership`, `dropMembership`,
`close`; events `message`, `listening`, `error`, `close`. A message is a `Uint8Array` whose
`toString('utf8' | 'hex' | 'base64')` reads it as a Buffer's does. No `connect()`.

### App and lifecycle

| | |
|---|---|
| `isWebOS`, `webOSVersion` | `true` and e.g. `'6.5.3'` on a TV |
| `getLaunchParams()` | The parameters the app was launched with |
| `addRelaunchListener((params) => {})` | The app was launched again while running (deep links; needs `handlesRelaunch` in `appinfo.json`). `Linking` gets the same as `url` events |
| `launchApp(appId, params?)`, `isAppInstalled(appId)` | Open another app |
| `addMemoryLevelListener((level, previous) => {})` | The TV's memory level: `normal`, `medium`, `low`, `critical` (`AppState` also sends `memoryWarning`) |
| `getPreviousCrash()` | The native crash that ended the last run, if any (signal, backtrace, last log lines) |
| `activateKeepAwake()`, `deactivateKeepAwake()`, `useKeepAwake()` | Hold off the screensaver (expo-keep-awake's API) |

`AppState` is `background` when another app or Home is in front, and `active` again when the user
returns; the app keeps running in the background.

### Native modules

Apps and libraries can ship native code as TurboModules in shared libraries; see
[libraries](libraries.md#native-modules).
