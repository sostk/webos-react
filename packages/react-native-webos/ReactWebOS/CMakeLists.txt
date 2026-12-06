cmake_minimum_required(VERSION 3.20)
project(react_native_webos C CXX)
set(CMAKE_CXX_STANDARD 20)
if(NOT RNW_TARGET)
  set(RNW_TARGET webos)
endif()
include(cmake/ReactNative.cmake)

file(GLOB RNW_SOURCES CONFIGURE_DEPENDS src/*.cpp src/render/*.cpp src/platform/*.cpp src/modules/*.cpp src/components/*/*.cpp src/compat/*.c)
add_executable(rnwebos ${RNW_SOURCES})
# the native-module SDK's header (ModuleLoader checks a library's ABI against it)
target_include_directories(rnwebos PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../sdk/include)
# the ICU C API Hermes's Intl calls, bridged to the TV's ICU: the same ICU settings as Hermes's build
set_source_files_properties(src/platform/IcuBridge.cpp src/modules/IntlModule.cpp PROPERTIES
  INCLUDE_DIRECTORIES "${RNW_THIRD_PARTY_DIR}/icu/include"
  COMPILE_DEFINITIONS "U_DISABLE_RENAMING=1;U_SHOW_CPLUSPLUS_API=0;U_HIDE_DRAFT_API=1;UCHAR_TYPE=char16_t")
target_include_directories(rnwebos PRIVATE src)
# SQLite's public header for the bridge to the TV's own libsqlite3 (platform/SqliteBridge.cpp), and
# nlohmann/json for the JSON functions it adds
set_source_files_properties(src/platform/SqliteBridge.cpp src/modules/SQLiteModule.cpp PROPERTIES
  INCLUDE_DIRECTORIES "${RNW_THIRD_PARTY_DIR}/sqlite;${REACT_THIRD_PARTY_NDK_DIR}/nlohmann_json/include")
# ThorVG's C API header only: libthorvg.so is loaded at runtime (render/LottieRenderer)
target_include_directories(rnwebos PRIVATE ${RNW_THIRD_PARTY_DIR}/thorvg/src/bindings/capi)
# TV-ABI headers (SDL 2.0.4, GLES2) ahead of the sysroot's newer copies; link the TV's own libraries,
# whose SONAMEs (libSDL2-2.0.so.0, libGLESv2.so.2) are the same on every webOS release.
target_include_directories(rnwebos BEFORE PRIVATE ${RNW_THIRD_PARTY_DIR}/webos-headers)
# the libjpeg headers for the runtime-opened JPEG fallback (two ABIs; see third_party/jpeg/README.md)
set_source_files_properties(src/render/JpegDecoder62.cpp src/render/JpegDecoder80.cpp PROPERTIES
  INCLUDE_DIRECTORIES ${RNW_THIRD_PARTY_DIR}/jpeg)
target_include_directories(rnwebos PRIVATE ${CMAKE_SYSROOT}/usr/include/glib-2.0 ${CMAKE_SYSROOT}/usr/lib/glib-2.0/include ${CMAKE_SYSROOT}/usr/include/freetype2 ${RNW_THIRD_PARTY_DIR}/stb)
target_compile_options(rnwebos PRIVATE -fexceptions -frtti -std=c++20 -DFOLLY_NO_CONFIG=1 -DHERMES_V1_ENABLED=1)
target_link_libraries(rnwebos PRIVATE ${RN_LINK_LIBS} SDL2 GLESv2 luna-service2 glib-2.0 dl -l:libatomic.a)
# Upstream's portable WebSocket client (Boost.Beast); used for Metro / inspector connections.
target_sources(rnwebos PRIVATE ${REACT_CXX_PLATFORM_DIR}/react/http/platform/cxx/WebSocketClient.cpp)
set_source_files_properties(src/compat/glibc_compat.c PROPERTIES COMPILE_DEFINITIONS _GNU_SOURCE)
# folly::Uri is used by the WebSocket client but not part of the folly_runtime source list.
target_sources(rnwebos PRIVATE ${REACT_THIRD_PARTY_NDK_DIR}/folly/folly/Uri.cpp)
# Developer tooling (key-injection FIFO). Release packages must be built with -DRNW_DEV_TOOLS=OFF.
option(RNW_DEV_TOOLS "Developer test hooks" ON)
if(RNW_DEV_TOOLS)
  target_compile_definitions(rnwebos PRIVATE RNW_DEV_TOOLS=1)
endif()
# LG's NDL media library (webOS <= 25) gets its video window from SDL by symbol name; these
# interposers (platform/VideoPlane.cpp) must be in the executable's dynamic symbol table.
target_link_options(rnwebos PRIVATE
  -Wl,--export-dynamic-symbol=SDL_webOSCreateExportedWindow
  -Wl,--export-dynamic-symbol=SDL_webOSSetExportedWindow
  -Wl,--export-dynamic-symbol=SDL_webOSExportedSetProperty
  -Wl,--export-dynamic-symbol=SDL_webOSDestroyExportedWindow)
