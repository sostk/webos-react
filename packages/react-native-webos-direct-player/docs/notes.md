# Notes: how LG's decoders behave

Facts only, for writing our own code. They come from LG's firmware (exported names in 16 images, webOS
1 to 26), our own tests, and the measurement documents of webos-native-app-kit and PlxNative (GPL; no
code of theirs is here).

| Fact | Source |
|---|---|
| `StarfishMediaAPIs` is on every webOS from 1 to 26; its forms are listed in native/src/Starfish.h | firmware |
| The TVs' own FFmpeg: none (1), 55 (2-3.5), 57 (4), 58 (5-24), 59 (25), 60 (26): so we bring ours | firmware |
| `Play()` before the load is complete does nothing | our TV test |
| `Seek(ms)` drops what is queued and starts a new time line at that time; not reliable on webOS 4 | PlxNative, kit |
| Sound the pipeline doesn't take is safe as AC-3; PCM plays about 0.4 s early on many TVs | PlxNative, kit |
| A film must be declared at its own frame rate, or 24 pictures a second judder | PlxNative |
| webOS 3 says it has Dolby Vision, but a load that declares it never starts | PlxNative |
| Why, on 3.5: libpf drops a profile above 7, and the decoder then takes it for 4, with two layers; only 5 is one layer (webOS 4: 5, 8, 9) | firmware |
| Profile 7: drop NAL 63 and layers above 0, rewrite NAL 62 for 8.1 (libdovi), declare profile 8 | libdovi, kit |
| webOS 1 and 2 number the events from 'loaded' on one lower: 21 loaded, 22 unloaded, 25 playing, 26 paused, 27 the end (webOS 3+: 22, 23, 26, 27, 28) | emulators |
| Event 18 with 61441 (0xF001: its buffer is full) or 61442 (0xF002: it ran dry) is a notice, not an error | firmware (libpf, webOS 2) |
| webOS 1: `Seek` of fed media is refused: load again | our emulator test |
| webOS 5+: `Seek` to between key pictures shows that very picture, if fed from the key picture before | our TV test |
| PCM needs its sound held back 400 ms on webOS 4 and later (250 on Bluetooth) | PlxNative, kit |
