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

# --- ThorVG (MIT, third_party/thorvg): libthorvg.so, the Lottie and SVG renderer behind the runtime's
# LottieAnimationView (lottie-react-native) and WebOSSvgView (react-native-svg). Not a module: the runtime dlopens it and uses its C API.
set(TVG "${RNW_REPO}/third_party/thorvg")
file(GLOB tvg_sources
  "${TVG}/src/common/*.cpp" "${TVG}/src/renderer/*.cpp" "${TVG}/src/renderer/cpu_engine/*.cpp"
  "${TVG}/src/modules/lottie/*.cpp" "${TVG}/src/modules/svg/*.cpp" "${TVG}/src/modules/png/static/*.cpp" "${TVG}/src/modules/jpg/static/*.cpp"
  "${TVG}/src/modules/raw/*.cpp" "${TVG}/src/modules/sfnt/*.cpp" "${TVG}/src/bindings/capi/*.cpp")
add_library(thorvg SHARED ${tvg_sources})
target_include_directories(thorvg PRIVATE "${CMAKE_CURRENT_LIST_DIR}/thorvg" "${TVG}/inc" "${TVG}/src/common"
  "${TVG}/src/renderer" "${TVG}/src/renderer/cpu_engine" "${TVG}/src/modules/lottie" "${TVG}/src/modules/svg" "${TVG}/src/modules/png/static"
  "${TVG}/src/modules/jpg/static" "${TVG}/src/modules/raw" "${TVG}/src/modules/sfnt" "${TVG}/src/bindings/capi")
target_compile_definitions(thorvg PRIVATE TVG_BUILD=1)
target_compile_options(thorvg PRIVATE -O2 -mfpu=neon -fno-exceptions -fno-rtti -w)
set_target_properties(thorvg PROPERTIES CXX_STANDARD 14 CXX_VISIBILITY_PRESET hidden POSITION_INDEPENDENT_CODE ON)
target_link_options(thorvg PRIVATE -static-libstdc++ -static-libgcc -Wl,-z,defs -Wl,--gc-sections
  "-Wl,--version-script=${CMAKE_CURRENT_LIST_DIR}/thorvg/thorvg.map")
# libgcc's getauxval (NEON detection) uses dlsym and comes last on the line: keep libdl
target_link_libraries(thorvg PRIVATE pthread m "-Wl,--no-as-needed" dl "-Wl,--as-needed")

# --- expo-sqlite: libExpoSQLite.so, the TurboModule WebOSSQLite (expo-sqlite/ExpoSQLiteWebOS.cpp)
# with SQLite (public domain, third_party/sqlite) built in, with expo-sqlite's own SQLite options.
# The TVs' libsqlite3 is not used: it is too old (3.7 to 3.23) and has no sessions or serialize.
# SQLite's symbols stay inside the module (the SDK's version script), apart from any other copy.
set(SQLITE "${RNW_REPO}/third_party/sqlite")
rnwebos_native_module(ExpoSQLite "${SQLITE}/sqlite3.c" "${CMAKE_CURRENT_LIST_DIR}/expo-sqlite/ExpoSQLiteWebOS.cpp")
target_include_directories(ExpoSQLite PRIVATE "${SQLITE}")
target_compile_definitions(ExpoSQLite PRIVATE
  SQLITE_ENABLE_BYTECODE_VTAB=1 SQLITE_TEMP_STORE=2 SQLITE_ENABLE_SESSION=1 SQLITE_ENABLE_PREUPDATE_HOOK=1
  SQLITE_ENABLE_MATH_FUNCTIONS=1 SQLITE_ENABLE_API_ARMOR=1 SQLITE_ENABLE_FTS4=1
  SQLITE_ENABLE_FTS3_PARENTHESIS=1 SQLITE_ENABLE_FTS5=1 SQLITE_DQS=0 HAVE_USLEEP=1 SQLITE_THREADSAFE=1)
set_source_files_properties("${SQLITE}/sqlite3.c" PROPERTIES COMPILE_OPTIONS "-w" COMPILE_DEFINITIONS _GNU_SOURCE)
target_link_libraries(ExpoSQLite PRIVATE dl m)
