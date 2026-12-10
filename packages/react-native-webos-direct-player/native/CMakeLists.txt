# SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.20)
project(direct_player C CXX)
set(RNWEBOS "" CACHE PATH "packages/react-native-webos of a react-native-webos checkout")
include("${RNWEBOS}/sdk/cmake/NativeModule.cmake")
set(FF "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg")

# FFmpeg (LGPL), a library of its own that can be replaced
file(WRITE "${CMAKE_BINARY_DIR}/empty.c" "")
add_library(directffmpeg SHARED "${CMAKE_BINARY_DIR}/empty.c")
target_link_options(directffmpeg PRIVATE -Wl,-Bsymbolic -Wl,-z,defs)
target_link_libraries(directffmpeg PRIVATE -Wl,--whole-archive "${FF}/lib/libavformat.a" "${FF}/lib/libavcodec.a" "${FF}/lib/libswresample.a" "${FF}/lib/libavutil.a" -Wl,--no-whole-archive z m pthread)

# libass and what it needs (FriBidi: LGPL), another
add_library(directass SHARED src/FontFamily.c)
target_include_directories(directass PRIVATE ass/include/freetype2)
target_link_options(directass PRIVATE -Wl,-Bsymbolic -Wl,-z,defs -Wl,--gc-sections "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/ass.map")
set(ASS "${CMAKE_CURRENT_SOURCE_DIR}/ass/lib")
target_link_libraries(directass PRIVATE -Wl,--whole-archive "${ASS}/libass.a" -Wl,--no-whole-archive "${ASS}/libharfbuzz.a" "${ASS}/libfreetype.a" "${ASS}/libfribidi.a" stdc++ m pthread)

rnwebos_native_module(directplayer src/DirectPlayer.cpp src/MediaSourcePlayer.cpp src/Mse.cpp src/Player.cpp src/Source.cpp src/Converter.cpp src/Manifest.cpp src/Stream.cpp src/Nal.cpp src/Pictures.cpp src/Png.cpp src/Styled.cpp src/Starfish.cpp src/Http.cpp)
target_include_directories(directplayer SYSTEM PRIVATE third_party third_party/curl/include "${FF}/include" ass/include)
target_compile_options(directplayer PRIVATE -Wall -ffunction-sections -fdata-sections "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=.")
target_link_options(directplayer PRIVATE -Wl,-Bsymbolic)
target_link_libraries(directplayer PRIVATE directffmpeg directass z m dl rt)
