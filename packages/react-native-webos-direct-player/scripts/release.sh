#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Releases this package: checks, then tags direct-player-v<version> and pushes the tag. The workflow
# .github/workflows/release-direct-player.yml builds it from source and publishes it to npm.
set -euo pipefail
cd "$(dirname "$0")/.."
fail() { echo "release: $*" >&2; exit 1; }
V=$(node -p "require('./package.json').version")
grep -qx "## $V" CHANGELOG.md || fail "CHANGELOG.md has no '## $V' section"
[ -z "$(git status --porcelain .)" ] || fail "commit or stash this package's changes first"
[ "$(git rev-parse --abbrev-ref HEAD)" = main ] || fail "release from main"
git fetch -q origin main
[ "$(git rev-parse HEAD)" = "$(git rev-parse origin/main)" ] || fail "main isn't pushed (or is behind origin)"
git tag -a "direct-player-v$V" -m "@react-native-webos/direct-player $V"
git push origin "direct-player-v$V"
