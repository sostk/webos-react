# An example native module: WebOSHelloNative (add, hostname, a callback, a JSI host object).
#   cmake -S packages/react-native-webos/sdk/example -B build/hello-native -G Ninja \
#     -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/webos.toolchain.cmake && cmake --build build/hello-native
cmake_minimum_required(VERSION 3.20)
project(hello_native CXX)
include(${CMAKE_CURRENT_LIST_DIR}/../cmake/NativeModule.cmake)
rnwebos_native_module(hello_native src/HelloNative.cpp)
