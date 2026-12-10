# Known limits (future work)

What react-native-webos does not do yet, or does differently from Android/iOS, gathered in one
place. Each entry says what is missing and, where known, why or how it could be done. Details of
what *is* done live in [the maintainer notes](development/handoff.md) (§6); keep the two in step when a limit is lifted.

## Runtime and performance

- **Reanimated has no worklet runtime** (decided 2026-12-04): its API runs on the JS thread. A
  busy JS thread stalls its animations: `requestAnimationFrame` runs at most once a display frame
  (60 Hz), fewer times while long JS work runs (24-26 a second during the compat suite).

## Reanimated layout animations

- Size changes (`width`/`height` in a preset or transition) scale the view's content instead of
  laying it out again.
- `layout` transitions start on `onLayout`: the view shows at its new place for one frame first.
- Origins are given in page coordinates (Android gives them relative to the parent): presets
  that mix origins with window sizes may differ slightly.
- An exiting view is kept as a static copy of its last frame: only its opacity, transform and
  background colour animate; it takes no focus or touches. A Lottie, SVG or video inside it is
  not drawn while it leaves.
- Shared element transitions (`sharedTransitionTag`) play between native-stack screens (push and
  pop), as a frame animation of the view: its content is scaled, as for size changes above.
  `SharedTransition.duration()` and `custom()` are followed; `progressAnimation` and gestures
  that drive a transition are not (the remote has no swipe back).

## Painter

- `drop-shadow()` in `filter`: a view with a background or border casts its box's shadow (children
  that overflow the box cast none; several shadows each cast the box's, not each other's); one
  without takes the shape of what it draws.
- A filter chain's colour functions (`brightness()`, ...) apply as one, whatever their place
  between its `blur()`s and `drop-shadow()`s.
- The shadow and gradient shaders are skipped if they fail to link (Mali-4xx untested).

## react-native-svg

- `ForeignObject` is not drawn.
- Filters: `feGaussianBlur` and drop shadows (`feDropShadow`, or `feOffset` with a blur, coloured by
  `feFlood` or `feColorMatrix`, as design tools export them) are drawn; the other primitives
  (`feTurbulence`, lighting, `feMorphology`, blend modes, ...) are accepted and have no effect, and
  a filter is read as a whole (a blur, or a shadow), not as a graph of primitives.
- `TextPath`: characters are placed one by one (no kerning or ligatures between them, so not for
  joined scripts such as Arabic); only the first subpath of the path is used, without the path's
  own `transform`; text in the `<Text>` outside the `TextPath` is not drawn; `method`, `spacing`
  and `side` are ignored. Characters are measured with the font Text uses; where ThorVG picks
  another (webOS 1), the spacing is slightly uneven.
- Bold text is the regular face drawn with an outline (ThorVG has no font weights); other weights
  draw regular.
- Elements take presses (`onPress`, `onPressIn/Out`, `onLongPress`) and the D-pad's focus, but no
  touch or pointer-move events (`onResponderMove`, gestures).

## Lottie

- Text filters (`textFiltersAndroid/IOS`), expressions (ThorVG's JerryScript left out).
- Image files of an animation loaded from http(s) are not fetched (embedded images, and files in
  the app or beside a local animation, are drawn).
- A `.lottie` file plays its first animation (the manifest's first); its theming, state machines
  and other animations are not used.
- `colorFilters` don't recolour text layers or image layers. A change of filters parses and
  loads the animation again (fine for occasional theme changes, not every frame).

## Video

- Subtitles: `vertical:` cues stand their characters upright (CJK's way; Latin is not turned
  sideways), without ruby; a placed cue's
  height is estimated from its line count (long lines that wrap may overlap the next cue).
- `startPosition` starts at a point the stream can start from: up to about 3 s before the one asked.
- DASH: a TV's player may refuse a stream that has VP9, Opus or WebVTT in MP4 (seen on webOS 4.5 to 6.5).
  An on-demand one is then loaded again without them, a few seconds later and without those
  subtitles; a live one fails. A stream whose `indexRange` is longer than its index (`sidx`) fails.
- Widevine is untested. PlayReady is confirmed on one TV (webOS 6.5).
- No CEA-608/708 captions inside the video stream, and no subtitle tracks muxed into MP4/MKV (the
  [direct player](#direct-player) shows those).
- Before webOS 5 the TV has one player: one `<Video>` at a time, and `cover` shows the whole
  picture (no cropping).
- A new `selectedAudioTrack` on an HLS or on-demand DASH stream loads the stream again at the same
  position (a short gap); a live DASH stream's track can't be changed.

## Direct player

`@react-native-webos/direct-player`'s `<DirectVideo>`:

- No DRM: a protected file or stream fails with an error; use `<Video>`.
- Dolby Vision from webOS 4 (webOS 3 lists it, but a load that declares it never starts). Profile 7
  plays as 8.1: its enhancement layer is dropped.
- VP9 and AV1 only where the TV's decoder takes them.
- No CEA-608/708 captions inside the video stream.
- webOS 1 refuses a seek in fed media: a seek loads the media again there, which is slower.

## Audio Guidance

- Role and state words ("button", "checked") follow the TV's menu language in English, German,
  French, Spanish, Italian, Portuguese, Dutch, Korean and Japanese; English in the others.
- webOS 1 has the setting but no speech service: nothing is said.

## Libraries

- react-native-webview needs `@react-native-webos/webview`; its pages are drawn by a small engine, not
  a browser: CSS masks only for icons (a solid colour cut out by one mask image), MediaSource in pages
  only with `@react-native-webos/direct-player`, no POST `source` and no `goForward` ([its README](../packages/react-native-webos-webview/README.md)).
- Nitro views are not supported (they need Fabric's C++); Nitro modules are.
- Expo: only the packages listed in [libraries](libraries.md#expo) have a webOS side (there is no
  general Expo module system); Expo's dev tools (Expo Go, the dev client,
  `expo start`) are not available. `expo/fetch` sends a streamed request body whole. expo-video plays only in a `VideoView`
  (no audio-only playback: use expo-audio; a player shown by several views plays in the first), without thumbnails,
  caching, on-screen controls, fullscreen or picture in picture. expo-audio plays but doesn't record; each loaded player takes one
  of the TV's media players (five from webOS 5, one before, shared with video). On webOS 3 (seen on
  Beanjar) a WAV never loads and stops later media from loading for a while, and audio-only HLS
  stalls: use AAC or MP3 files. webOS 1 plays no HLS over
  https; webOS 1 and 2 ignore `volume` and `muted`. expo-secure-store's file is not encrypted.
  expo-sqlite uses the TV's own SQLite, so SQL syntax newer than its version isn't there: UPSERT
  (3.24) needs webOS 22+, except that before it a prepared `ON CONFLICT DO NOTHING`, and an
  `ON CONFLICT (...) DO UPDATE SET c = excluded.c, ...` that inserts every column and sets every
  other one from `excluded`, run as `INSERT OR IGNORE` / `INSERT OR REPLACE` (so the kv-store
  and `localStorage` work everywhere; not in `execAsync`); window functions (3.25) need webOS
  22+, RETURNING and `->`/`->>` need webOS 24+,
  FTS5 needs webOS 22+ (FTS3/FTS4 work everywhere); `json_each` and `json_tree` need webOS 22+.
  On webOS 1-3.5 (SQLite before 3.9) a JSON value made by one JSON function nests in another
  only when it is passed straight in, not through a string column. No sessions (no TV's SQLite
  has the extension), SQLCipher or sqlite-vec. Its async calls run on
  the database's own thread (opening it doesn't); a call waits up to 5 s (a sync one 1 s) for another
  connection's lock on the file, then fails with "database is locked".

## Parked (by decision, to come back to)

- The 1-hour showcase memory soak.
