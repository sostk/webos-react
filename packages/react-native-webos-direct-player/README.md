# @react-native-webos/direct-player

A video player for [react-native-webos](https://github.com/sostk/webos-react) apps on LG TVs. It reads
the file itself and feeds the TV's hardware decoders, instead of handing a URL to LG's player.

```sh
npm install @react-native-webos/direct-player
```

```jsx
import DirectVideo from '@react-native-webos/direct-player';

<DirectVideo style={StyleSheet.absoluteFill} source={{uri: 'https://example.com/film.mkv'}}
  onError={e => console.warn(e.error.errorText)} />
```

It needs react-native-webos-core 0.1.2 or later, and `"transparent": true` in the app's `webos/appinfo.json`
(new apps have it).

- **Files**: MKV, MP4, MPEG-TS, over HTTP(S) or on the TV
- **Streams**: HLS and DASH, live too; the picture's size follows the connection (`maxHeight`, `maxBitrate`).
  Not ones with DRM: use react-native-webos's `<Video>`
- **Picture**: H.264, HEVC, and VP9 or AV1 where the TV decodes them; HDR10, HLG, Dolby Vision. Profile 7
  (UHD Blu-ray) is played as 8.1
- **Sound**: AAC, AC-3 and E-AC-3 as they are; FLAC, Opus, Vorbis, MP3, DTS, TrueHD and PCM as AC-3, or
  in stereo as 16-bit PCM (`losslessStereo`; if it is out of step, `audioDelay`)
- **Speed**: `rate`, 0.5 to 2, with the sound's pitch kept
- **Subtitles**: PGS (Blu-ray), DVD, DVB, ASS and SSA with all their styling, SRT, WebVTT; those in the
  video, and WebVTT or SRT files (`textTracks`)

## Props

| Prop | |
|---|---|
| `source` | `{uri, headers, startPosition}` (`startPosition` in milliseconds) |
| `paused`, `resizeMode` | As on `<Video>` |
| `rate` | Speed, 0.5 to 2 |
| `selectedAudioTrack`, `selectedTextTrack` | `{type: 'index' \| 'language' \| 'title', value}`, or `{type: 'disabled'}` for no subtitles |
| `textTracks` | Subtitle files: `[{uri, title, language, type}]`. In `onLoad`'s `textTracks` they come after the video's own |
| `subtitleStyle` | The subtitles' text style |
| `maxHeight`, `maxBitrate` | HLS and DASH: the largest picture height, and bits a second, to play |
| `losslessStereo`, `audioDelay` | Stereo as PCM; milliseconds the sound is held back |
| `onLoad`, `onProgress`, `onBuffer`, `onSeek`, `onEnd`, `onError` | `onLoad` gives the duration and the tracks; `onProgress` the position, the duration (`seekableDuration`) and how far it has read ahead (`playableDuration`) |

To seek, call `seek(seconds)` on its ref. `directVideoSupport()` says whether the TV can play with it.

## In WebView pages

With `@react-native-webos/webview` in the same app, its pages get MediaSource: what their players
append to their SourceBuffers is played by this package, in the `<video>` element's place. Nothing to
set up.

## Licence

MIT. FFmpeg and FriBidi come with it in separate libraries under the LGPL: see [licenses](licenses/README.md).
