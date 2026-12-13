# Changelog

## 0.2.3

Lightwebview 777bb68 → 463def5: what Next.js and React sites need, each of which threw and stopped the
page's script before.

- `<style>` elements have real style sheets: `insertRule` and `deleteRule` write into them, so
  CSS-in-JS libraries (Stitches, Emotion, styled-components) style the page; `@media` rules have their
  own `cssRules`; `document.styleSheets`.
- `ResizeObserver` entries have `contentBoxSize`, `borderBoxSize` and `devicePixelContentBoxSize`;
  `DOMRect` and `DOMRectReadOnly`.
- `removeAttributeNode` and `setAttributeNode` (React's hydration).
- `Intl.DisplayNames` (English names) and `Intl.Segmenter`.
- Selectors: `:focus`, `:focus-within` and `:focus-visible` match the focused element, `:scope` the
  element asked, `:lang()` and `:dir()` by attribute; `:visited`, `:fullscreen` and other states the
  engine never has match nothing instead of throwing.

## 0.2.2

Lightwebview 37c3a9c → 777bb68.

- Streams: `ReadableStream` (with BYOB readers, `tee`, `pipeTo`, `pipeThrough`, async iteration),
  `WritableStream`, `TransformStream`, `TextEncoderStream` and `TextDecoderStream`; `response.body` and
  `Blob.stream()` are streams, and a `Response` can be made from one. Next.js pages stopped at
  "ReadableStream is not defined" before.
- `TextDecoder` decodes a stream (`{stream: true}`) and takes `fatal` and `ignoreBOM`.
- The remote's focus goes into iframes: an embedded player's play button (YouTube's) takes the focus
  and OK clicks it.

## 0.2.1

- `@react-native-webos/direct-player` (0.2.1 or later) is a peer dependency, so npm installs it with
  this package: pages' MediaSource players (YouTube, hls.js, dash.js, Shaka) need it.

## 0.2.0

For react-native-webos-core 0.2.1 and later (images drawn under their element's opacity, failed
requests in the log). Lightwebview 7ad1f04 → 37c3a9c.

- Pages: Web Workers, `structuredClone`, `Intl` (English), XML `DOMParser`, an in-memory IndexedDB,
  `NodeList` and window `error` events; gradients drawn under the element's opacity; a frame's page
  draws nothing outside the frame's box.
- MediaSource: `timestampOffset` on fMP4, more than 64 cues, the EME interfaces (no DRM yet), and
  MediaSource attached by a `<source>` element and `load()` (Shaka Player, dash.js).
- srcdoc and `about:blank` frames send their parent's URL as Referer (YouTube embeds nested in one).
- 37c3a9c's network changes (libcurl.so.5, OpenSSL 1.0 locks) are the engine's own HTTP, which this
  package's build leaves out: pages here go through react-native-webos's HTTP, which already has both.

## 0.1.0

The first release: react-native-webview for react-native-webos 0.2.0 and later, on Lightwebview.

- Pages drawn in the app: HTML and CSS (with CSS masks for icons), images, web fonts, SVG.
- The remote moves between links and fields; OK follows a link; the TV's keyboard types in forms.
- `source` (`uri`, `html` with `baseUrl`), `injectedJavaScript` (before and after load), `postMessage`
  both ways, `onNavigationStateChange`, `onLoadStart`/`onLoadEnd`/`onError`, `reload`, `goBack`.
- Cookies and localStorage kept between launches (not with `incognito`).
- `<video>` and `<audio>` on the TV's players: files, HLS and DASH by URL, with `controls`, `poster`
  and `playbackRate`; MediaSource with `@react-native-webos/direct-player`.
