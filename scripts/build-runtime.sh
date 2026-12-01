#!/usr/bin/env bash
# Builds the webOS runtime (packages/react-native-webos/ReactWebOS) in both flavours:
#   build/runtime-webos          developer build (test hooks)
#   build/runtime-webos-release  release build (-DRNW_DEV_TOOLS=OFF)
# Needs: scripts/fetch-deps.sh, scripts/build-hermes.sh and scripts/codegen.sh done once.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=$ROOT/packages/react-native-webos/ReactWebOS
for flavour in dev release; do
  out=$ROOT/build/runtime-webos; tools=ON
  [ $flavour = release ] && { out=$ROOT/build/runtime-webos-release; tools=OFF; }
  cmake -S "$SRC" -B "$out" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/webos.toolchain.cmake" \
        -DCMAKE_BUILD_TYPE=Release -DRNW_DEV_TOOLS=$tools >/dev/null
  cmake --build "$out"
done
