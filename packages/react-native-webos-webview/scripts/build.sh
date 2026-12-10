#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds webos/modules/liblightwebview.so for the TV: Lightwebview at the commit in engine.lock (or the
# checkout in LIGHTWEBVIEW_SRC), its dependencies as its tools/fetch-deps.sh pins them, and patches/ on
# top: they leave out what the runtime provides (patches/README.md). PC=1 builds for this PC instead
# and runs the tests.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
read -r _ url commit < <(grep -v '^#' "$root/engine.lock")
cache=$root/build/cache src=$root/build/src/lightwebview
mkdir -p "$cache"

# Lightwebview with its dependencies, kept between builds
if [ -n "${LIGHTWEBVIEW_SRC:-}" ]; then
  base=$cache/local
  rsync -a --delete --exclude '/build*' --exclude '/.git' "$LIGHTWEBVIEW_SRC/" "$base/"
else
  base=$cache/$commit
  if [ ! -d "$base/.git" ]; then
    git clone -q "$url" "$base"
  fi
  git -C "$base" -c advice.detachedHead=false checkout -q "$commit"
fi
# a local checkout is used as it is (its dependencies fetched and patched by its own fetch-deps.sh)
[ -n "${LIGHTWEBVIEW_SRC:-}" ] || (cd "$base" && tools/fetch-deps.sh >/dev/null)

# a fresh copy with the patches: patches/lightwebview/ to Lightwebview itself, patches/<dep>/ to third_party/<dep>
rm -rf "$src" && mkdir -p "$src"
rsync -a --exclude '/build*' --exclude '.git' "$base/" "$src/"
for dir in "$root"/patches/*/; do
  name=$(basename "$dir")
  target=$src
  [ "$name" = lightwebview ] || target=$src/third_party/$name
  for patch in "$dir"*.patch; do
    [ -f "$patch" ] || continue
    patch -s -p1 -d "$target" < "$patch"
    echo "patched $name: $(basename "$patch")"
  done
done

if [ "${PC:-}" = 1 ]; then
  cmake -S "$root/native" -B "$root/build/pc" -G Ninja -DCMAKE_BUILD_TYPE=Release -DLIGHTWEBVIEW_DIR="$src" >/dev/null
  cmake --build "$root/build/pc"
  "$root/native/test/run.sh" "$root/build/pc/webview-test"
  exit
fi
sdk=${WEBOS_SDK:-$HOME/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot}
cmake -S "$root/native" -B "$root/build/webos" -G Ninja -DCMAKE_BUILD_TYPE=MinSizeRel -DLIGHTWEBVIEW_DIR="$src" \
      -DCMAKE_TOOLCHAIN_FILE="$root/../../cmake/webos.toolchain.cmake" >/dev/null
cmake --build "$root/build/webos"
# the licences of what the library holds: Lightwebview's MIT engine and the libraries built into it
lic=$root/licenses
rm -rf "$lic" && mkdir -p "$lic"
cp "$src/LICENSE" "$lic/Lightwebview.txt"
cp "$src/third_party/quickjs/LICENSE" "$lic/QuickJS-ng.txt"
cp "$src/third_party/lexbor/LICENSE" "$lic/lexbor-LICENSE.txt"
cp "$src/third_party/lexbor/NOTICE" "$lic/lexbor-NOTICE.txt"
cp "$src/third_party/litehtml/LICENSE" "$lic/litehtml.txt"
cp "$src/third_party/nanosvg/LICENSE.txt" "$lic/nanosvg.txt"
mkdir -p "$root/webos/modules"
"$sdk/bin/arm-webos-linux-gnueabi-strip" -o "$root/webos/modules/liblightwebview.so" "$root/build/webos/modules/liblightwebview.so"
ls -l "$root/webos/modules/liblightwebview.so"
