# @react-native-webos/webview

[react-native-webview](https://github.com/react-native-webview/react-native-webview) for
[react-native-webos](https://github.com/sostk/webos-react): web pages drawn inside the app, with the
TV's remote. The engine is [Lightwebview](https://github.com/sostk/Lightwebview) (QuickJS-ng, lexbor,
litehtml), built small for this package: its fonts, images, network and international domain names
come from the react-native-webos runtime ([patches](patches/README.md)). It is not a full browser.

```sh
npm install @react-native-webos/webview @react-native-webos/direct-player react-native-webview
```

Keep importing `react-native-webview`: react-native-webos's Metro config gives webOS builds this
package instead, and the CLI packages its engine (`webos/modules/liblightwebview.so`, 2.2 MB, loaded
only when a WebView appears).

```js
import {WebView} from 'react-native-webview';

<WebView source={{uri: 'https://example.com/'}} onMessage={e => console.log(e.nativeEvent.data)} />
```

## The remote

With the WebView focused, the arrows move between the page's links, buttons and fields (and scroll
when there are none more that way on screen); at the page's edge focus leaves the WebView. OK clicks
the focused element; on a text field it brings up the TV's keyboard. The Magic Remote clicks, scrolls
with its wheel and hovers.

## What works

`source` (`uri` with `headers`, or `html` with `baseUrl`), `injectedJavaScript`,
`injectedJavaScriptBeforeContentLoaded`, `onMessage` with `window.ReactNativeWebView.postMessage`,
`onLoadStart`, `onLoad`, `onLoadEnd`, `onLoadProgress`, `onError`, `onNavigationStateChange`,
`onShouldStartLoadWithRequest`, `originWhitelist`, `userAgent`, `applicationNameForUserAgent`,
`domStorageEnabled`, `incognito`, `startInLoadingState` with `renderLoading`, `renderError`, and the
ref methods `goBack`, `reload`, `stopLoading`, `injectJavaScript`, `postMessage` and `requestFocus`.
Cookies and localStorage are kept between launches (not with `incognito`), apart from the app's own.

`blockedUrls` (this package's own prop) keeps requests from being made: a regular expression, or a list of
them, tested against each URL, for ads and trackers (`blockedUrls={[/\.cfd\//, 'doubleclick[.]net']}`).
Some embed players swallow every click until their ad window opens, so blocking their ad host is what
makes their buttons work with the remote. It is read when the page is created.

## Video and audio in pages

A page's `<video>` and `<audio>` play on the TV's own players, as `<Video>` does: files, HLS and DASH
by URL, with the page's events (`playing`, `timeupdate`, `ended`, ...), `currentTime`, `duration`,
seeking and volume. The picture shows in the element's place, fitted in its box, and follows the page
as it scrolls. `controls` draws a bar with play or pause, the time and progress (on a playing video
only while the remote is on it), and OK plays and pauses; `poster` shows until the video plays;
`playbackRate` goes to the TV's player, which plays other rates without sound. A player starts when
the page plays the element, so a page may hold more videos than the TV has players (five; one
before webOS 5).

MediaSource, for players that fetch and append their own segments (YouTube's, dash.js, hls.js,
Shaka): offered by `@react-native-webos/direct-player` (a peer dependency of this package), which plays them on the
TV's decoders in the element's place. Without it `MediaSource` is not defined, and such players fall
back to giving the element their stream's URL where they can. `isTypeSupported` says yes to MP4 and
WebM with the codecs the direct player plays on that TV; so far it is tested with MP4 (H.264 and AAC)
on webOS 6.

Not offered: drawing video frames on a canvas, seeking from the controls bar.

## Not yet

- CSS masks other than icons (a solid colour cut out by one mask image draws; masked text, images
  and gradients draw unmasked). Lightwebview's
  [limitations](https://github.com/sostk/Lightwebview#limitations) apply too.
- A POST `source` (loaded with GET), `goForward`, `javaScriptEnabled={false}`, file uploads.

## Building the engine

`scripts/build.sh` fetches Lightwebview at the commit in `engine.lock`, applies `patches/` and builds
`webos/modules/liblightwebview.so` with react-native-webos's toolchain (`PC=1`: a PC build and its
tests, `native/test`). `LIGHTWEBVIEW_SRC=<checkout>` builds from a local Lightwebview instead.

## Licence

MIT. The engine library holds Lightwebview's engine (MIT) and the libraries built into it, whose
licences are in the package's `licenses/`: QuickJS-ng (MIT), lexbor (Apache-2.0), litehtml
(BSD-3-Clause) and nanosvg (zlib).
