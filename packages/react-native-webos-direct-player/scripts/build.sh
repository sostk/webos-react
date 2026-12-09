#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds webos/modules/, in a checkout of sostk/webos-react. First: the repository's
# scripts/fetch-toolchain.sh and scripts/fetch-deps.sh, then build-ffmpeg.sh and build-ass.sh here. For Dolby Vision
# conversion: rustup, with its armv7-unknown-linux-gnueabi target.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
RNWEBOS=${RNWEBOS:-$root/../..}
sdk=${WEBOS_SDK:-$HOME/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot}
cmake -S "$root/native" -B "$root/build/native" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$RNWEBOS/cmake/webos.toolchain.cmake" -DRNWEBOS="$RNWEBOS/packages/react-native-webos" >/dev/null
cmake --build "$root/build/native"
RUSTUP_TOOLCHAIN=${RUSTUP_TOOLCHAIN:-1.98.0} \
  CARGO_TARGET_ARMV7_UNKNOWN_LINUX_GNUEABI_LINKER="$sdk/bin/arm-webos-linux-gnueabi-gcc" RUSTFLAGS="--remap-path-prefix=$HOME=." \
  "${CARGO:-$HOME/.cargo/bin/cargo}" build --release --manifest-path "$root/native/dovi/Cargo.toml" --target armv7-unknown-linux-gnueabi --target-dir "$root/build/dovi"
out=$root/webos/modules
mkdir -p "$out"
for lib in "$root"/build/native/lib{directplayer,directffmpeg,directass}.so "$root/build/dovi/armv7-unknown-linux-gnueabi/release/libdirectdovi.so"; do
  "$sdk/bin/arm-webos-linux-gnueabi-strip" --strip-unneeded -o "$out/$(basename "$lib")" "$lib"
done
ls -l "$out"
