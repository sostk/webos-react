#!/usr/bin/env bash
# Everything a release is built from, from a fresh clone: the webOS toolchain (downloaded when
# $WEBOS_SDK has none), React Native and its native deps, Hermes, codegen, both runtimes, the
# prebuilt native modules, then the unit tests. Used by .github/workflows/release.yml; runs the
# same on a Linux x86-64 machine with git, curl, cmake, ninja, a host C++ compiler, Python 3 and
# Node 20+.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
step() { echo; echo "== $* ($(date +%H:%M:%S))"; }

# webosbrew's buildroot toolchain (GCC 16, glibc 2.12 sysroot): the release this project uses
TOOLCHAIN_TAG=${TOOLCHAIN_TAG:-2026.08-webos}
export WEBOS_SDK=${WEBOS_SDK:-$HOME/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot}
if [ ! -x "$WEBOS_SDK/bin/arm-webos-linux-gnueabi-g++" ]; then
  step "toolchain $TOOLCHAIN_TAG"
  mkdir -p "$(dirname "$WEBOS_SDK")"
  curl -fsSL --retry 5 "https://github.com/openlgtv/buildroot-nc4/releases/download/$TOOLCHAIN_TAG/arm-webos-linux-gnueabi_sdk-buildroot-x86_64.tar.gz" \
    | tar -xz -C "$(dirname "$WEBOS_SDK")"
  "$WEBOS_SDK/relocate-sdk.sh" >/dev/null
fi
"$WEBOS_SDK/bin/arm-webos-linux-gnueabi-g++" --version | head -1

step "dependencies (React Native, Hermes, boost, folly, ICU, ...)"
./scripts/fetch-deps.sh
step "npm workspaces"
npm ci --no-audit --no-fund
step "Hermes (host compiler + armv7 VM)"
./scripts/build-hermes.sh
step "codegen"
./scripts/codegen.sh
step "runtimes (developer and release)"
./scripts/build-runtime.sh
./scripts/stage-runtime.sh
step "prebuilt native modules"
./scripts/build-modules.sh
step "unit tests"
npm test
step "done"
ls -la packages/react-native-webos/runtime packages/react-native-webos/prebuilt/*
