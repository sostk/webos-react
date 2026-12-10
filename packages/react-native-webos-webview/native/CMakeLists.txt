# SPDX-License-Identifier: MIT
# liblightwebview.so: Lightwebview's engine (MIT: its src/ and include/ only) behind the runtime's WebView
# contract (sdk/include/react-native-webos/WebViewEngine.h). scripts/build.sh fetches the pinned
# Lightwebview and builds this for the TV; on a PC it builds the same library and a test for it.
cmake_minimum_required(VERSION 3.20)
project(rnw_webview C CXX)

set(LIGHTWEBVIEW_DIR "" CACHE PATH "A Lightwebview checkout with its dependencies fetched (tools/fetch-deps.sh)")
set(RNW_SDK "${CMAKE_CURRENT_SOURCE_DIR}/../../react-native-webos/sdk" CACHE PATH "react-native-webos's SDK")
if (NOT EXISTS "${LIGHTWEBVIEW_DIR}/include/lightwebview.hpp")
    message(FATAL_ERROR "LIGHTWEBVIEW_DIR is not a Lightwebview checkout: ${LIGHTWEBVIEW_DIR}")
endif ()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE MinSizeRel)
endif ()
# every object in its own section, so the link drops what the WebView never calls
string(APPEND CMAKE_C_FLAGS " -ffunction-sections -fdata-sections")
string(APPEND CMAKE_CXX_FLAGS " -ffunction-sections -fdata-sections")
if (WEBOS)
    # the runtime's toolchain reads <features.h> first (glibc212-compat.h), before lexbor's own defines
    string(APPEND CMAKE_C_FLAGS " -D_GNU_SOURCE")
endif ()

# the engine, nothing else of Lightwebview (its webview/, viewer/ and examples/ are GPL: not built)
set(LWV_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LWV_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LWV_BUILD_VIEWER OFF CACHE BOOL "" FORCE)
set(LWV_BUILD_RENDER ON CACHE BOOL "" FORCE)
# the size patches (patches/, applied by scripts/build.sh): what the runtime or lexbor already does
set(LITEHTML_NO_GUMBO ON CACHE BOOL "" FORCE)  # lexbor parses the HTML: litehtml's own parser is not needed
add_subdirectory("${LIGHTWEBVIEW_DIR}" lightwebview EXCLUDE_FROM_ALL)
# patches/lexbor: URLs as UTF-8 only, IDNA from the runtime (lexbor's encoding and Unicode tables left out)
target_compile_definitions(lexbor_static PRIVATE LXB_URL_UTF8_ONLY LXB_URL_EXTERNAL_IDNA)
# patches/lightwebview: HTTP from the runtime (the engine's own libcurl loader left out)
target_compile_definitions(lightwebview PRIVATE LWV_EXTERNAL_HTTP)

find_package(Threads REQUIRED)
add_library(rnw_webview SHARED src/Engine.cpp)
set_target_properties(rnw_webview PROPERTIES OUTPUT_NAME lightwebview CXX_VISIBILITY_PRESET hidden
                      VISIBILITY_INLINES_HIDDEN ON LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/modules")
target_include_directories(rnw_webview PRIVATE "${RNW_SDK}/include" "${LIGHTWEBVIEW_DIR}/src")
target_link_libraries(rnw_webview PRIVATE lightwebview_render Threads::Threads ${CMAKE_DL_LIBS})
target_compile_options(rnw_webview PRIVATE -Wall -Wextra)
# exports rnw_webview_engine only: the engine's libraries (and libstdc++, linked statically on the TV) stay inside
target_link_options(rnw_webview PRIVATE -Wl,--exclude-libs,ALL -Wl,--gc-sections -Wl,-z,defs -Wl,--as-needed)

if (NOT WEBOS)
    enable_testing()
    add_executable(webview-test test/test.cpp)
    # the system's libcurl is opened at run time, with Lightwebview's copy of its headers
    target_include_directories(webview-test PRIVATE "${RNW_SDK}/include" "${LIGHTWEBVIEW_DIR}/third_party/curl/include")
    target_link_libraries(webview-test PRIVATE rnw_webview Threads::Threads ${CMAKE_DL_LIBS})
    add_test(NAME webview COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/test/run.sh" $<TARGET_FILE:webview-test>)
endif ()
