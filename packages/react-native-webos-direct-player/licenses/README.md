# Third-party software

This package's own code is MIT. It is built with:

| | Licence | Where |
|---|---|---|
| [FFmpeg](https://ffmpeg.org) 9.0 | LGPL-2.1-or-later ([text](FFmpeg-LGPL-2.1.txt)) | `libdirectffmpeg.so`, unmodified. To change or replace it: `scripts/build-ffmpeg.sh` (it downloads the exact source), then `scripts/build.sh` |
| [libdovi](https://github.com/quietvoid/dovi_tool) (`dolby_vision` 3.4.0) and its crates | MIT (bitstream-io, crc, anyhow, tinyvec and others: MIT or Apache-2.0) | `libdirectdovi.so` |
| [JSON for Modern C++](https://github.com/nlohmann/json) 3.11.3 | MIT ([text](nlohmann-json-MIT.txt)) | `libdirectplayer.so` |
| [curl](https://curl.se) 7.87.0, headers only | curl ([text](curl.txt)) | `libdirectplayer.so` |

An app that ships this player should include this folder. LG's libraries are used from the TV and are
not included.
