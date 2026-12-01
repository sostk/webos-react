#!/usr/bin/env bash
# Copies the built runtimes (stripped) into packages/react-native-webos/runtime/ for publishing:
#   rnwebos          developer build (test hooks: key FIFO)
#   rnwebos-release  release build (-DRNW_DEV_TOOLS=OFF)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
STRIP=${WEBOS_SDK:-$HOME/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot}/bin/arm-webos-linux-gnueabi-strip
DEST=$ROOT/packages/react-native-webos/runtime
mkdir -p "$DEST"
"$STRIP" -o "$DEST/rnwebos" "$ROOT/build/runtime-webos/rnwebos"
"$STRIP" -o "$DEST/rnwebos-release" "$ROOT/build/runtime-webos-release/rnwebos"
ls -la "$DEST"
