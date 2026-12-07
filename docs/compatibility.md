# Compatibility

One runtime binary (armv7, glibc ≤ 2.12 symbols, static C++ runtime) runs on every webOS release.
It is tested on a real TV (LG OLED65C1, webOS 6.5.3) and on emulated LG firmware of every release
([Beanjar](https://github.com/webosbrew/beanjar)), with the tests in
[docs/development/testing.md](development/testing.md).

## Results (2026-12-05, Beanjar 0.9.0)

Each VM: install the test app (`apps/tests`; then still separate apps); **catalogue**: its catalogue page draws and is still running 45 s
later (images, Luna, native-driver animation); **video**: a playback of the Sintel trailer (HTTPS
MP4) reaches `playing`; **keyboard**: a focused `TextInput` brings up the TV's on-screen keyboard;
**compat**: the library suite (30 checks); **showcase**: the showcase page draws and
keeps running.

| webOS | Firmware (board) | Catalogue | Video | Keyboard | Compat | Showcase |
|---|---|---|---|---|---|---|
| 1 | 05.06.10 (WT1H) | ✅ | ✅ | ✅ LG SDL's¹ | 28/30² | ✅ |
| 2 | 04.06.75 (W15M) | ✅ | ✅ | ✅ | 28/30² | ✅ |
| 3 | 05.70.50 (W16R) | ✅ | ✅ | ✅ | 29/30 | ✅ |
| 3.5 | 06.10.65 (W17H) | ✅ | ✅ | ✅ | 28/30² | ✅ |
| 4 | 05.50.70 (W18R, LK) | ✅ | ✅ | ✅ | 27/30² | ✅ |
| 4 | 05.50.70 (W18H, SK8000) | ✅ | ✅ | ✅ | 29/30 | ✅ |
| 4.5 | 05.40.97 (W19P, UM7500) | ✅ | ✅ | ✅ | 28/30² | ✅ |
| 4.5 | 05.50.00 (W19O, OLED C9) | ✅ | Beanjar³ | ✅ | 28/30³ | ✅ |
| 5 | 04.64.00 (W20H) | ✅ | ✅ | ✅ | 28/30² | ✅ |
| 6 | 03.53.45 (W21O) | ✅ | ✅ | ✅ | 29/30 | ✅ |
| 6 | 03.53.46 (W21P, K7LP) | ✅ | ✅ | ✅ | 28/30² | ✅ |
| **6.5.3** | **real TV**, OLED65C1, Mali-G51 | ✅ | ✅ picture | ✅ | 29/30 | ✅ |
| 22 | 04.40.93 (W22O) | ✅ | ✅ | ✅ | 29/30 | ✅ |
| 23 | 13.30.85 | ✅ | ✅ | ✅ | 29/30 | ✅ |
| 24 | 23.23.30 (W24G) | ✅ | ✅ | ✅ | 29/30 | ✅ |
| 25 | 33.31.68 | ✅ | ✅ | ✅ | 29/30 | ✅ |
| 26 | 43.21.94 | ✅ | ✅ | ✅ | 29/30 | ✅ |

The one check that fails everywhere is `react-native-webview`, which isn't supported.

1. webOS 1's SDL 2.0.0 doesn't expose the app's Wayland surface, so the runtime uses LG SDL's own
   keyboard there instead of its `text_model` client.
2. `requestAnimationFrame` (and once Reanimated, which animates on it) timed out while the suite
   ran all its checks at once on the VM's emulated CPU. Run alone (`scripts/beanjar/only.sh`) they
   pass on these VMs: 56–61 frames a second, frames at least 14.4 ms apart.
3. Beanjar limit: this image has no emulated video decoder (NDL "Playing error"), so video and the
   suite's react-native-video check fail.

Earlier rounds of this matrix found and fixed:
- webOS 1: LG's SDL 2.0.0 has no `SDL_GL_GetDrawableSize` (resolved at runtime now).
- webOS 1, 4.5, 5: OpenSSL 1.0.x needs application-installed thread locks for concurrent HTTPS
  (installed at runtime when the TV's libcrypto has that API).
- webOS 3, 4.5: no LG Smart UI bold face (synthetic bold now).
- webOS 5: LG's SDL loads libwayland-client privately, so the keyboard client looks it up by
  name (it fell back to SDL's keyboard before).
- webOS 6.5 (the TV): LG SDL's keyboard crashed about 1 launch in 5; the runtime's own
  `text_model` client replaced it.

## Video (`<Video>`, LG NDL media URL player)

The matrix's video test opens the demo's player (OK on a card, OK on Play), lets it play for 50 s
and reads the `[media]` lines of the runtime log. Details from the 2026-12-02 run with the Sintel
trailer (H.264 + AAC, 854x480, HTTPS; Beanjar 0.8.1):

| webOS | Result |
|---|---|
| 1 | ✅ plays, placed in the view (NDL → `com.webos.service.tv.display/setDisplayWindow`). Its NDL fetches `file://`, `file:` and `http:` only: HTTPS goes through the runtime's loopback bridge (`platform/HttpsBridge`, the TV's libcurl, Range passed through; the loop's seek back works). |
| 2 | ✅ plays, placed in the view (NDL binds through ACB itself: `tv.display` gets 320,150 1280x720) |
| 3, 3.5 | ✅ plays, placed in the view |
| 4 (W18R, LK) | ✅ plays, placed in the view (3/3 runs) |
| 4.5 (W19P, UM7500) | ✅ plays, placed in the view |
| 4.5 (W19O, OLED C9) | emulator limit: the image's hardware decoder (`omx_lxvideodec`, LG LX) fails to open the VM's `/dev/vdec` (`lxvdec_open() Failed!!` in a bare `gst-launch`), so qtdemux has nowhere to send the streams. `onError` reaches JS. Same symptom on the webOS 6 W21O image. |
| 5 | ✅ plays: videoInfo, sourceInfo, loadCompleted, playing, position |
| 6 (W21O image) | the load reaches starfish-media-pipeline, which reads the tracks, then fails in `qtdemux` (also from a local file): an emulator limit. `onError` reaches JS (NDL 100 "Playing error").  **Plays with Beanjar 0.9.0** (2026-12-05). |
| 6 (K7LP board) | ✅ plays |
| 6.5.3 **real TV** | ✅ plays, the picture seen in the view's box under the UI. Checked 2026-12-03 with `tools/vtgrab`: reopen after BACK plays again in the pooled window; `resizeMode` contain/cover/stretch fill a 1280x540 box as expected; `rate` 2 doubles the position's speed; `volume`/`muted` calls are accepted (not listened to) |

| 22, 23, 24, 25 | ✅ plays |
| 26 | ✅ plays (`NDL_MediaInitWithWindowId`) |

Before webOS 5, `libNDL_media` has one global player (no `NDL_MediaSetPlayer`): one `<Video>`
plays at a time, and `NDL_MediaSetDisplayWindow(x, y, w, h, mode)` takes mode 1 (window) or 2
(full screen); NDL then places the picture through ACB (webOS 2-4.x) or the TV display service
(webOS 1). webOS 1-2 have `NDL_MediaLoad(uri)` instead of `NDL_MediaLoadWithOption`, webOS 1
`NDL_MediaStop` instead of `NDL_MediaUnload`.

On the VMs the box stays black in `beanjar screenshot` (a host-side capture that should include
video windows): Beanjar's media helper opens the video stream and gets its caps but creates no
decoder and receives no packets for a URL played this way, while it decodes the audio. Playback
is therefore read from the events and the advancing position; on the real TV the picture shows. On the TV a missing file gives NDL 202 "Media Not
Found" through `onError`.

On the TV, `SDL_webOSSetExportedWindow` ignores its source rectangle and keeps the picture's
aspect inside the destination, so `cover` and `stretch` looked like `contain`. The runtime places
the window with `SDL_webOSExportedSetCropRegion(id, whole source, shown part, destination)` when
the TV's SDL has it, and falls back to `SetExportedWindow` otherwise.

The VMs run the TV's ARM user space under qemu-arm on an x86-64 KVM guest: fine for
compatibility, not for CPU timings. How to run the matrix: [testing](development/testing.md).
