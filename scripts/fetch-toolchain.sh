#!/usr/bin/env bash
# The webOS toolchain, downloaded to $WEBOS_SDK when that has none.
set -euo pipefail
# webosbrew's buildroot toolchain (GCC 16, glibc 2.12 sysroot): the release this project uses
TOOLCHAIN_TAG=${TOOLCHAIN_TAG:-2026.08-webos}
WEBOS_SDK=${WEBOS_SDK:-$HOME/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot}
if [ ! -x "$WEBOS_SDK/bin/arm-webos-linux-gnueabi-g++" ]; then
  echo "toolchain $TOOLCHAIN_TAG"
  mkdir -p "$(dirname "$WEBOS_SDK")"
  curl -fsSL --retry 5 "https://github.com/openlgtv/buildroot-nc4/releases/download/$TOOLCHAIN_TAG/arm-webos-linux-gnueabi_sdk-buildroot-x86_64.tar.gz" \
    | tar -xz -C "$(dirname "$WEBOS_SDK")"
  "$WEBOS_SDK/relocate-sdk.sh" >/dev/null
fi
"$WEBOS_SDK/bin/arm-webos-linux-gnueabi-g++" --version | sed -n 1p
