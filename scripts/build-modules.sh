#!/usr/bin/env bash
# Builds the native modules for community libraries (packages/react-native-webos/modules) from
# node_modules and stages them, stripped, into packages/react-native-webos/prebuilt/<package>/
# with the library version they were built from (version). The CLI packages a library's modules
# into apps that depend on that version of it.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SDK=${WEBOS_SDK:-$HOME/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot}
SRC=$ROOT/packages/react-native-webos/modules
OUT=$ROOT/build/modules
DEST=$ROOT/packages/react-native-webos/prebuilt
NODE_MODULES=${RNW_NODE_MODULES:-$ROOT/node_modules}
cmake -S "$SRC" -B "$OUT" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/webos.toolchain.cmake" \
  -DRNW_NODE_MODULES="$NODE_MODULES" >/dev/null
cmake --build "$OUT"
rm -rf "$DEST"
node -e '
const fs = require("fs"), path = require("path"), {execFileSync} = require("child_process");
const [src, out, dest, nodeModules, strip] = process.argv.slice(1);
const manifest = JSON.parse(fs.readFileSync(path.join(src, "modules.json"), "utf8"));
// an entry is the libraries of the package, or {libs, anyVersion}: libraries that do not compile
// code of the package (ThorVG for lottie-react-native) go into apps with any version of it ("*")
for (const [pkg, entry] of Object.entries(manifest)) {
  const libs = Array.isArray(entry) ? entry : entry.libs;
  const version = !Array.isArray(entry) && entry.anyVersion ? "*"
    : JSON.parse(fs.readFileSync(path.join(nodeModules, pkg, "package.json"), "utf8")).version;
  const dir = path.join(dest, pkg);
  fs.mkdirSync(dir, {recursive: true});
  for (const lib of libs) execFileSync(strip, ["--strip-unneeded", "-o", path.join(dir, lib), path.join(out, lib)]);
  fs.writeFileSync(path.join(dir, "version"), version + "\n");
  console.log(`${pkg}@${version}: ${libs.join(", ")}`);
}' "$SRC" "$OUT" "$DEST" "$NODE_MODULES" "$SDK/bin/arm-webos-linux-gnueabi-strip"
