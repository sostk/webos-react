# libjpeg-turbo headers

`jpeglib.h`, `jmorecfg.h` and `jerror.h` are copied unchanged from libjpeg-turbo 3.2.0 (the webOS
NDK sysroot). `jconfig.h` is the sysroot's with `JPEG_LIB_VERSION` taken from
`RNW_JPEG_LIB_VERSION`, so one header set can describe both ABIs found on TVs: `libjpeg.so.62`
(jpeg6b API, e.g. webOS 6.5: libjpeg-turbo 2.0.0) and `libjpeg.so.8`.

Nothing links against libjpeg: `ReactWebOS/src/render/JpegDecoder*.cpp` open it at runtime, as a
fallback for JPEGs that stb_image can't decode. License: IJG / BSD-style, see
https://github.com/libjpeg-turbo/libjpeg-turbo/blob/main/LICENSE.md
