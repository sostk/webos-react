# rnwebos_native_module(<target> <sources...>): a native module library for react-native-webos.
#
#   cmake_minimum_required(VERSION 3.20)
#   project(my_module CXX)
#   include(<react-native-webos>/sdk/cmake/NativeModule.cmake)
#   rnwebos_native_module(my_module src/MyModule.cpp)
#
# Configure with the runtime's toolchain (-DCMAKE_TOOLCHAIN_FILE=<repo>/cmake/webos.toolchain.cmake).
# The result, lib<target>.so, goes in the app's webos/modules/ (or a library's webos/modules/): the
# CLI packages it as lib/modules/ and the runtime loads it at start (see include/react-native-webos/
# NativeModule.h). Headers come from the react-native-webos checkout (RNW_ROOT, found from this file).
get_filename_component(RNW_SDK_DIR "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
get_filename_component(RNW_ROOT "${RNW_SDK_DIR}/../../.." ABSOLUTE)
set(RNW_RN_DIR "${RNW_ROOT}/third_party/react-native/packages/react-native" CACHE PATH "React Native source")
set(RNW_DEPS_DIR "${RNW_ROOT}/third_party/deps/third-party" CACHE PATH "React Native's third-party sources")

# SHARED_API: a library other modules link against (target_link_libraries), such as Nitro's core:
# its symbols stay visible. Every module finds such libraries beside it ($ORIGIN: lib/modules/).
function(rnwebos_native_module target)
  cmake_parse_arguments(ARG "SHARED_API" "" "" ${ARGN})
  set(common "${RNW_RN_DIR}/ReactCommon")
  add_library(${target} SHARED ${ARG_UNPARSED_ARGUMENTS}
    # the out-of-line parts of the APIs a module uses, compiled into the module (see NativeModule.h)
    "${common}/jsi/jsi/jsi.cpp"
    "${common}/react/nativemodule/core/ReactCommon/TurboModule.cpp")
  set_target_properties(${target} PROPERTIES
    CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "\$ORIGIN")
  if(NOT ARG_SHARED_API)
    set_target_properties(${target} PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
  endif()
  target_include_directories(${target} PRIVATE
    "${RNW_SDK_DIR}/include"
    "${common}" "${common}/jsi" "${common}/callinvoker" "${common}/react/nativemodule/core"
    "${common}/react/bridging" "${common}/react/timing" "${common}/react/debug"
    "${common}/react/utils/platform/cxx" "${common}/react/featureflags" "${common}/reactperflogger"
    "${common}/logger" "${common}/runtimeexecutor"
    "${RNW_DEPS_DIR}/folly" "${RNW_DEPS_DIR}/glog/exported" "${RNW_DEPS_DIR}/fmt/include"
    "${RNW_DEPS_DIR}/boost/boost_1_83_0" "${RNW_DEPS_DIR}/double-conversion" "${RNW_DEPS_DIR}/fast_float/include")
  target_compile_definitions(${target} PRIVATE
    FOLLY_NO_CONFIG=1 FOLLY_HAVE_CLOCK_GETTIME=1 FOLLY_USE_LIBCPP=1 FOLLY_CFG_NO_COROUTINES=1 FOLLY_MOBILE=0
    FOLLY_HAVE_PTHREAD=1 FOLLY_HAVE_XSI_STRERROR_R=1 NDEBUG)
  target_compile_options(${target} PRIVATE -fexceptions -frtti -O2)
  # everything but rnw_native_modules stays inside; every symbol resolved at link time
  target_link_options(${target} PRIVATE -Wl,--exclude-libs,ALL -Wl,-z,defs -Wl,--gc-sections)
  if(NOT ARG_SHARED_API)
    target_link_options(${target} PRIVATE "-Wl,--version-script=${RNW_SDK_DIR}/cmake/module.map")
  endif()
  target_link_libraries(${target} PRIVATE pthread)
endfunction()
