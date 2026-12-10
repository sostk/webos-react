#!/usr/bin/env bash
# Checks a release of the three npm packages, and starts it with --tag.
#
#   scripts/release.sh         check: versions, staged runtimes, packs, a new app from the packs
#   scripts/release.sh --tag   the same, then tag v<version> and push the tag: the release workflow
#                              (.github/workflows/release.yml) builds it from source and publishes it
#
# Set TV=<ip> (a rooted TV, as for tv.sh) to also install and launch the new app on it.
# Set FIRMWARE_LIBS=<dir> (a directory per firmware, from scripts/beanjar/firmware-libs.sh) to also
# check that the runtimes and modules link against each firmware's libraries.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
PUBLISH=${1:-}
fail() { echo "release: $*" >&2; exit 1; }
step() { echo; echo "== $*"; }

PKGS=(packages/@react-native-webos/template packages/@react-native-webos/cli packages/react-native-webos)
version() { node -p "require('./$1/package.json').version"; }
V=$(version packages/react-native-webos)

step "versions ($V)"
for p in "${PKGS[@]}"; do [ "$(version "$p")" = "$V" ] || fail "$p is $(version "$p"), not $V"; done
[ "$(node -p "require('./packages/react-native-webos/package.json').dependencies['@react-native-webos/cli']")" = "$V" ] || fail "react-native-webos-core must depend on @react-native-webos/cli $V"
[ "$(node -p "require('./packages/@react-native-webos/cli/package.json').dependencies['@react-native-webos/template']")" = "$V" ] || fail "the cli must depend on @react-native-webos/template $V"
grep -q "\"react-native-webos-core\": \"^$V\"" packages/@react-native-webos/template/template/package.json || fail "the template must depend on react-native-webos-core ^$V"
grep -q "^## $V" CHANGELOG.md || fail "CHANGELOG.md has no '## $V' section"

step "working tree"
[ -z "$(git status --porcelain)" ] || { git status --short; fail "commit or stash your changes first"; }

step "runtimes (staged from the current build)"
for b in runtime-webos runtime-webos-release; do
  [ -f "build/$b/rnwebos" ] || fail "build/$b/rnwebos missing: scripts/build-runtime.sh"
done
./scripts/stage-runtime.sh >/dev/null
for m in react-native-nitro-modules react-native-mmkv lottie-react-native react-native-svg; do
  [ -f "packages/react-native-webos/prebuilt/$m/version" ] || fail "prebuilt/$m missing: scripts/build-modules.sh"
done

if [ -n "${FIRMWARE_LIBS:-}" ]; then
  step "symbols against each firmware ($FIRMWARE_LIBS)"
  BINS=(packages/react-native-webos/runtime/rnwebos packages/react-native-webos/runtime/rnwebos-release packages/react-native-webos/prebuilt/*/*.so)
  for fw in "$FIRMWARE_LIBS"/*/; do
    out=$(python3 scripts/check-symbols.py "$fw" "${BINS[@]}") || { echo "$out"; fail "$(basename "$fw"): missing symbols"; }
    echo "$(basename "$fw"): ok"
  done
fi

step "tests"
npm test --silent

step "pack"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT   # the packs, the local registry and the new app: about 0.5 GB a run
for p in "${PKGS[@]}"; do (cd "$p" && npm pack --silent --pack-destination "$OUT" >/dev/null); done
ls -la "$OUT"
has() { grep -qx "package/$2" <<<"$(tar -tzf "$OUT/$1")"; } # (a listing read in full: pipefail)
for t in react-native-webos-template react-native-webos-cli react-native-webos-core; do
  has "$t-$V.tgz" LICENSE || fail "$t-$V.tgz has no LICENSE"
done
has "react-native-webos-core-$V.tgz" runtime/rnwebos-release || fail "no release runtime in the pack"
has "react-native-webos-core-$V.tgz" THIRD_PARTY_NOTICES.md || fail "no THIRD_PARTY_NOTICES.md in the pack"

step "a new app from the packs (through a local registry, as from npm)"
# Verdaccio on 127.0.0.1 holds the packs and proxies everything else to npm; nothing is published.
REG=http://127.0.0.1:4873
curl -s "$REG/-/ping" >/dev/null && fail "something already listens on 127.0.0.1:4873 (an old registry?)"
mkdir -p "$OUT/registry"
cat > "$OUT/registry/config.yaml" <<YAML
storage: $OUT/registry/storage
auth: {htpasswd: {file: $OUT/registry/htpasswd}}
uplinks: {npmjs: {url: https://registry.npmjs.org/}}
packages:
  'react-native-webos-core': {access: \$all, publish: \$all}
  '@react-native-webos/*': {access: \$all, publish: \$all}
  '**': {access: \$all, proxy: npmjs}
listen: 127.0.0.1:4873
max_body_size: 100mb
log: {type: stdout, format: pretty, level: error}
YAML
setsid npx --yes verdaccio@6 --config "$OUT/registry/config.yaml" >"$OUT/registry/log" 2>&1 &
REG_PID=$!
trap 'kill -- -$REG_PID 2>/dev/null; rm -rf "$OUT"' EXIT   # its whole process group, then the folder
until curl -s "$REG/-/ping" >/dev/null; do sleep 1; done
TOKEN=$(curl -s -X PUT -H 'content-type: application/json' -d "{\"name\":\"check$$\",\"password\":\"check-$$-$RANDOM\"}" \
  "$REG/-/user/org.couchdb.user:check$$" | node -pe 'JSON.parse(require("fs").readFileSync(0)).token')
printf 'registry=%s/\n//127.0.0.1:4873/:_authToken=%s\n' "$REG" "$TOKEN" > "$OUT/registry/npmrc"
for t in react-native-webos-template react-native-webos-cli react-native-webos-core; do
  npm publish --userconfig "$OUT/registry/npmrc" "$OUT/$t-$V.tgz" >/dev/null
done
APP=$OUT/SmokeApp
# (its own npm cache: npx would run an earlier version it has cached)
(cd "$OUT" && npm_config_cache="$OUT/npm-cache" npm_config_userconfig="$OUT/registry/npmrc" npx --yes "react-native-webos-core@$V" init SmokeApp --id org.reactnative.webos.smoke >/dev/null)
grep -q "\"react-native-webos-core\": \"^$V\"" "$APP/package.json" || fail "the new app isn't from the $V template"
(cd "$APP" && npm_config_userconfig="$OUT/registry/npmrc" npm install --no-audit --no-fund >/dev/null && npx react-native package-webos --release | tail -1)
IPK=$APP/build/webos/org.reactnative.webos.smoke_0.1.0_arm.ipk
[ -f "$IPK" ] || fail "the new app didn't package"
if [ -n "${TV:-}" ]; then
  step "the new app on the TV ($TV)"
  ./scripts/tv.sh install "$IPK" | grep -o '"state":"[a-z]*"'
  ./scripts/tv.sh launch org.reactnative.webos.smoke >/dev/null; sleep 10
  ./scripts/tv.sh sh 'grep -c "first frame" /tmp/org.reactnative.webos.smoke.log' | grep -q '^1$' || fail "the new app didn't draw on the TV"
  ./scripts/tv.sh close org.reactnative.webos.smoke >/dev/null
  echo "drew its first frame"
fi

if [ "$PUBLISH" != "--tag" ]; then
  echo; echo "release $V checks passed. Tag it (the release workflow builds and publishes): scripts/release.sh --tag"
  exit 0
fi

step "tag v$V"
[ "$(git rev-parse --abbrev-ref HEAD)" = main ] || fail "release from main"
git fetch -q origin main
[ "$(git rev-parse HEAD)" = "$(git rev-parse origin/main)" ] || fail "main isn't pushed (or is behind origin): git push origin main first"
git tag -a "v$V" -m "react-native-webos $V"
git push origin "v$V"
echo; echo "pushed v$V: the release workflow now builds it from source, publishes it to npm and creates"
echo "the GitHub release: gh run watch \$(gh run list --workflow release.yml -L 1 --json databaseId -q '.[0].databaseId')"
