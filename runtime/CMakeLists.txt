cmake_minimum_required(VERSION 3.20)
project(react_native_webos C CXX)
set(CMAKE_CXX_STANDARD 20)
if(NOT RNW_TARGET)
  set(RNW_TARGET webos)
endif()
include(cmake/ReactNative.cmake)

file(GLOB RNW_SOURCES CONFIGURE_DEPENDS src/*.cpp src/render/*.cpp src/platform/*.cpp src/modules/*.cpp src/components/*/*.cpp src/compat/*.c)
add_executable(rnwebos ${RNW_SOURCES})
target_include_directories(rnwebos PRIVATE src)
# TV-ABI headers (SDL 2.0.4, GLES2) ahead of the sysroot's newer copies; link the TV's own libraries,
# whose SONAMEs (libSDL2-2.0.so.0, libGLESv2.so.2) are the same on every webOS release.
target_include_directories(rnwebos BEFORE PRIVATE ${CMAKE_SOURCE_DIR}/../third_party/webos-headers)
target_include_directories(rnwebos PRIVATE ${CMAKE_SYSROOT}/usr/include/glib-2.0 ${CMAKE_SYSROOT}/usr/lib/glib-2.0/include ${CMAKE_SYSROOT}/usr/include/freetype2 ${CMAKE_SOURCE_DIR}/../third_party/stb)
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
