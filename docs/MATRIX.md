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

Beanjar emulates the GPU through virgl and has no real TV keyboard or video decoder, so the
TV keyboard and media paths are verified on real hardware only. Run it with
`~/beanjar-lab/home/rn-matrix.sh IPK APPID VM...` inside the beanjar container.
