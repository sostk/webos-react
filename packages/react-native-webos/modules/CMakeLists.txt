# Native modules for community libraries whose iOS/Android code has a C++ core: built from the
# app's node_modules with react-native-webos's SDK, staged by scripts/build-modules.sh into
# packages/react-native-webos/prebuilt/<npm package>/, from where the CLI packages them into apps
# that depend on that package.
#   react-native-nitro-modules -> libNitroModules.so (Nitro's core; the others link it)
#   react-native-mmkv          -> libNitroMmkv.so (+ Tencent's MMKV core, third_party/mmkv)
cmake_minimum_required(VERSION 3.20)
project(rnwebos_modules C CXX ASM)
include(${CMAKE_CURRENT_LIST_DIR}/../sdk/cmake/NativeModule.cmake)
get_filename_component(RNW_REPO "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
set(RNW_NODE_MODULES "${RNW_REPO}/node_modules" CACHE PATH "node_modules with the libraries")

# --- Nitro Modules
set(NITRO "${RNW_NODE_MODULES}/react-native-nitro-modules")
file(GLOB_RECURSE nitro_sources "${NITRO}/cpp/core/*.cpp")
file(GLOB nitro_dirs LIST_DIRECTORIES true "${NITRO}/cpp/core/*")
list(FILTER nitro_dirs EXCLUDE REGEX "\\.(c|h)pp$")
# <NitroModules/X.hpp>, as Nitro's packages for Android and iOS lay out its headers
set(nitro_include "${CMAKE_CURRENT_BINARY_DIR}/nitro-include")
file(GLOB_RECURSE nitro_headers "${NITRO}/cpp/core/*.hpp" "${NITRO}/cpp/threading/*.hpp")
foreach(h ${nitro_headers})
  get_filename_component(n "${h}" NAME)
  configure_file("${h}" "${nitro_include}/NitroModules/${n}" COPYONLY)
endforeach()
set(NITRO_INCLUDES ${nitro_dirs} "${NITRO}/cpp/threading" "${nitro_include}")
rnwebos_native_module(NitroModules SHARED_API ${nitro_sources}
  "${CMAKE_CURRENT_LIST_DIR}/react-native-nitro-modules/NitroWebOS.cpp")
target_include_directories(NitroModules PRIVATE ${NITRO_INCLUDES})
# NitroTypeInfo.cpp uses std::unordered_map without including it (other toolchains pull it in)
target_compile_options(NitroModules PRIVATE -include unordered_map)

# --- react-native-mmkv
set(MMKV_RN "${RNW_NODE_MODULES}/react-native-mmkv")
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory("${RNW_REPO}/third_party/mmkv/Core" mmkv-core EXCLUDE_FROM_ALL)
file(GLOB mmkv_sources "${MMKV_RN}/cpp/*.cpp" "${MMKV_RN}/nitrogen/generated/shared/c++/*.cpp")
rnwebos_native_module(NitroMmkv ${mmkv_sources} "${CMAKE_CURRENT_LIST_DIR}/react-native-mmkv/MMKVWebOS.cpp")
target_include_directories(NitroMmkv PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/react-native-mmkv/include" "${RNW_REPO}/third_party/mmkv/Core"
  "${MMKV_RN}/cpp" "${MMKV_RN}/nitrogen/generated/shared/c++" ${NITRO_INCLUDES})
target_compile_options(core PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_CURRENT_LIST_DIR}/react-native-mmkv/glibc-compat.h>")
# react-native-mmkv uses std::function and std::remove_if without their headers
target_compile_options(NitroMmkv PRIVATE "SHELL:-include functional" "SHELL:-include algorithm")
target_link_libraries(NitroMmkv PRIVATE NitroModules core pthread)
