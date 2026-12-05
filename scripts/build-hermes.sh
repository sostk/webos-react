#!/usr/bin/env bash
# Builds Hermes twice: host tools (hermesc, to compile JS bundles to bytecode) and the target VM
# (libhermesvm, armv7 webOS). Output: build/hermes-host, build/hermes-webos.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
H=$ROOT/third_party/hermes
JSI=$ROOT/third_party/react-native/packages/react-native/ReactCommon/jsi
TYPE=${BUILD_TYPE:-Release}
COMMON=(-G Ninja -DHERMES_ENABLE_TEST_SUITE=OFF -DHERMES_BUILD_SHARED_JSI=OFF -DJSI_DIR="$JSI"
        -DHERMES_ENABLE_DEBUGGER=ON -DHERMES_UNICODE_LITE=ON -DHERMES_ENABLE_INTL=OFF)
# 1) host compilers
cmake -S "$H" -B "$ROOT/build/hermes-host" "${COMMON[@]}" -DCMAKE_BUILD_TYPE=Release -DHERMES_ENABLE_TOOLS=ON >/dev/null
cmake --build "$ROOT/build/hermes-host" --target hermesc shermes
# 2) target VM, with Intl on the TV's own ICU: compiled against ICU's C headers only, its calls
#    bridged at run time by the runtime's src/platform/IcuBridge.cpp
cmake -S "$H" -B "$ROOT/build/hermes-webos" "${COMMON[@]}" -DCMAKE_BUILD_TYPE=$TYPE \
  -DHERMES_ENABLE_INTL=ON -DHERMES_ICU_BRIDGE_INCLUDE="$ROOT/third_party/icu/include" \
  -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/webos.toolchain.cmake" \
  -DIMPORT_HOST_COMPILERS="$ROOT/build/hermes-host/ImportHostCompilers.cmake" \
  -DHERMESVM_HEAP_HV_MODE=HEAP_HV_PREFER32 -DHERMES_ENABLE_TOOLS=ON \
  -DHERMES_IS_MOBILE_BUILD=ON -DHERMESVM_ALLOW_JIT=0 -DLIBREADLINE_FOUND=OFF -DLIBTINFO_FOUND=OFF >/dev/null
# (only the VM: the hermes CLI tool would need ICU linked in, which the TV reaches through the bridge)
cmake --build "$ROOT/build/hermes-webos" --target hermesvm
