#!/usr/bin/env bash
# Stage + package an example/app: runtime binary + Hermes bundle + webos/ assets -> out/*.ipk
#   package-app.sh examples/hello
set -euo pipefail
WEBOS_SDK_BIN=${WEBOS_SDK:-$HOME/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot}/bin
ROOT=$(cd "$(dirname "$0")/.." && pwd)
APP=$(cd "$1" && pwd)
STAGE=$ROOT/build/stage/$(basename "$APP")
rm -rf "$STAGE"; mkdir -p "$STAGE"
cp "$APP"/webos/* "$STAGE/"
cp "$APP/build/index.hbc" "$STAGE/index.hbc"
"$WEBOS_SDK_BIN/arm-webos-linux-gnueabi-strip" -o "$STAGE/rnwebos" "$ROOT/build/runtime-webos/rnwebos" 2>/dev/null \
  || cp "$ROOT/build/runtime-webos/rnwebos" "$STAGE/rnwebos"
python3 "$ROOT/scripts/mkipk.py" --app-dir "$STAGE" --out "$ROOT/out"
