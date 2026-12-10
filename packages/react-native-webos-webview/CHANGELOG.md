# Changelog

## 0.1.0

The first release: react-native-webview for react-native-webos 0.2.0 and later, on Lightwebview.

- Pages drawn in the app: HTML and CSS (with CSS masks for icons), images, web fonts, SVG.
- The remote moves between links and fields; OK follows a link; the TV's keyboard types in forms.
- `source` (`uri`, `html` with `baseUrl`), `injectedJavaScript` (before and after load), `postMessage`
  both ways, `onNavigationStateChange`, `onLoadStart`/`onLoadEnd`/`onError`, `reload`, `goBack`.
- Cookies and localStorage kept between launches (not with `incognito`).
- `<video>` and `<audio>` on the TV's players: files, HLS and DASH by URL, with `controls`, `poster`
  and `playbackRate`; MediaSource with `@react-native-webos/direct-player`.
