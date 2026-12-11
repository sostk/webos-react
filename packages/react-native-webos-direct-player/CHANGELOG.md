# Changelog

## 0.2.1

- Resuming and seeking work on servers that send the whole file for `bytes=0-` but take other ranges,
  saying `Accept-Ranges: bytes` (Cloudflare does, for URLs ending in `.mkv`): it read from the start.
- `isTypeSupported` checks size, frame rate, bitrate and the probe's values against the TV's limits.
- MediaSource: steps forward of under half a second are played through, not sought.

## 0.2.0

- Plays web pages' MediaSource for `@react-native-webos/webview` (`rnw_media_source_player()`, in
  react-native-webos's SDK as `MediaSourcePlayer.h`): with this package in an app, its WebView pages
  get MediaSource (with react-native-webos-core 0.2.0 or later).
- `onProgress` also gives `playableDuration`: how far the player has read ahead.
- `subtitleDelay`: ms the subtitles are shown later (earlier if negative), text and picture ones alike.

## 0.1.1

- Subtitles that are pictures (PGS, DVD, DVB), ASS and SSA with all their styling, and subtitle files (`textTracks`).
- Subtitles change on time (100 ms, was 200).

## 0.1.0

The first release.

- **Files and streams**: MKV, MP4, MPEG-TS, HLS and DASH (live too, without DRM), on webOS 1–26.
- **Picture**: H.264, HEVC, VP9 and AV1 where the TV decodes them; HDR10, HLG and Dolby Vision (webOS 4 and
  later; profile 7 is played as 8.1).
- **Sound**: what the TV's decoder doesn't take (FLAC, Opus, DTS, TrueHD, ...) is made into AC-3 or PCM.
- Text subtitles, audio tracks, exact seeking, speeds from 0.5 to 2.
