# Compatibility matrix

One runtime binary (armv7, glibc ≤ 2.12 symbols, static C++ runtime) on every release. Tested with
the example catalogue app (focus, scrolling, HTTPS images, Luna, native-driver animation):
**first frame** = the runtime rendered; **alive** = still running 45 s later, after images loaded.

| webOS | Firmware (Beanjar VM unless noted) | LG SDL | Result |
|---|---|---|---|
| 1 | 05.06.10 (WT1H) | 2.0.0 | ✅ |
| 2 | 04.06.75 (W15M) | 2.0.3 | ✅ |
| 3 | 05.70.50 (W16R) | 2.0.3 | ✅ |
| 3.5 | 06.10.65 (W17H) | 2.0.4 | ✅ |
| 4 | 05.50.70 (W18H) | 2.0.5 | ✅ |
| 4.5 | 05.50.00 (W19O) | 2.0.5 | ✅ |
| 5 | 04.64.00 (W20H) | 2.0.10 | ✅ |
| 6 | 03.53.45 (W21O) | 2.0.10 | ✅ |
| 6 (K7LP board) | 03.53.46 (W21P) | 2.0.10 | ✅ |
| 6.5.3 | **real TV**, OLED65C1PTB, Mali-G51 | 2.0.10 | ✅ (all features verified by hand) |
| 22 | 04.40.93 (W22O) | 2.0.14 | ✅ |
| 23 | 13.30.85 | 2.0.14 | ✅ |
| 24 | 23.23.30 (W24G) | 2.0.14 | ✅ |
| 25 | 33.31.68 | 2.0.14 | ✅ |
| 26 | 43.21.94 | 2.0.14 | ✅ |

Found and fixed by the matrix:
- webOS 1: LG's SDL 2.0.0 has no `SDL_GL_GetDrawableSize` (resolved at runtime now).
- webOS 1, 4.5, 5: OpenSSL 1.0.x needs application-installed thread locks for concurrent HTTPS
  (installed at runtime when the TV's libcrypto has that API).
- webOS 3, 4.5: no LG Smart UI bold face (synthetic bold now).

## Video (`<Video>`, LG NDL media URL player)

`VIDEO=1 rn-matrix.sh ...` opens the demo's player (OK on a card, OK on Play), lets it play for
50 s and reads the `[media]` lines of the runtime log. Run 2026-12-02 with the Sintel trailer
(H.264 + AAC, 854x480, HTTPS):

| webOS | Result |
|---|---|
| 1 | ✅ plays, placed in the view (NDL → `com.webos.service.tv.display/setDisplayWindow`). Its NDL fetches `file://`, `file:` and `http:` only: HTTPS goes through the runtime's loopback bridge (`platform/HttpsBridge`, the TV's libcurl, Range passed through; the loop's seek back works). |
| 2 | ✅ plays, placed in the view (NDL binds through ACB itself: `tv.display` gets 320,150 1280x720) |
| 3, 3.5 | ✅ plays, placed in the view |
| 4 | not run: the app did not get its window (the splash stayed; surface-manager "client doesn't have enough permission"), before any media code. Intermittent on this image, also seen before the video work. |
| 4.5 | emulator limit: the image's hardware decoder (`omx_lxvideodec`, LG LX) fails to open the VM's `/dev/vdec` (`lxvdec_open() Failed!!` in a bare `gst-launch`), so qtdemux has nowhere to send the streams. `onError` reaches JS. Same symptom on the webOS 6 W21O image. |
| 5 | ✅ plays: videoInfo, sourceInfo, loadCompleted, playing, position |
| 6 (W21O image) | the load reaches starfish-media-pipeline, which reads the tracks, then fails in `qtdemux` (also from a local file): an emulator limit. `onError` reaches JS (NDL 100 "Playing error"). |
| 6 (K7LP board) | ✅ plays |
| 6.5.3 **real TV** | ✅ plays, the picture seen in the view's box under the UI |
| 22, 23, 24, 25 | ✅ plays |
| 26 | ✅ plays (`NDL_MediaInitWithWindowId`) |

Before webOS 5, `libNDL_media` has one global player (no `NDL_MediaSetPlayer`): one `<Video>`
plays at a time, and `NDL_MediaSetDisplayWindow(x, y, w, h, mode)` takes mode 1 (window) or 2
(full screen); NDL then places the picture through ACB (webOS 2-4.x) or the TV display service
(webOS 1). webOS 1-2 have `NDL_MediaLoad(uri)` instead of `NDL_MediaLoadWithOption`, webOS 1
`NDL_MediaStop` instead of `NDL_MediaUnload`.

On the VMs the screenshot shows the UI only (the video plane is not in it); playback is read
from the events and the advancing position. On the TV a missing file gives NDL 202 "Media Not
Found" through `onError`.

Beanjar emulates the GPU through virgl and has no real TV keyboard, so the TV keyboard is
verified on real hardware only. The VMs run the TV's ARM user space under qemu-arm on an x86-64
KVM guest: fine for compatibility, not for CPU timings. Run it with
`~/beanjar-lab/home/rn-matrix.sh IPK APPID VM...` inside the beanjar container.
