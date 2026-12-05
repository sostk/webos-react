// ThorVG's build configuration (its Meson build generates this): the software rasterizer with
// NEON, threads, and the loaders Lottie files use (Lottie, embedded PNG/JPEG images, fonts), and
// SVG for react-native-svg.
#pragma once
#define THORVG_VERSION_STRING "1.1.4"
#define THORVG_THREAD_SUPPORT 1
#define THORVG_CPU_ENGINE_SUPPORT 1
#define THORVG_NEON_SUPPORT 1
#define THORVG_LOTTIE_LOADER_SUPPORT 1
#define THORVG_SVG_LOADER_SUPPORT 1
#define THORVG_PNG_LOADER_SUPPORT 1
#define THORVG_JPG_LOADER_SUPPORT 1
#define THORVG_SFNT_LOADER_SUPPORT 1
#define THORVG_TTF_LOADER_SUPPORT 1
#define THORVG_CAPI_BINDING_SUPPORT 1
#define THORVG_FILE_IO_SUPPORT 1
