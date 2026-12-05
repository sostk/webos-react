#!/usr/bin/env bash
# Checks a release of the three npm packages, and publishes it with --publish.
#
#   scripts/release.sh             check: versions, staged runtimes, packs, a new app from the packs
#   scripts/release.sh --publish   the same, then npm publish (template, cli, react-native-webos)
#
# Set TV=<ip> (a rooted TV, as for tv.sh) to also install and launch the new app on it.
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
[ "$(node -p "require('./packages/react-native-webos/package.json').dependencies['@react-native-webos/cli']")" = "$V" ] || fail "react-native-webos must depend on @react-native-webos/cli $V"
[ "$(node -p "require('./packages/@react-native-webos/cli/package.json').dependencies['@react-native-webos/template']")" = "$V" ] || fail "the cli must depend on @react-native-webos/template $V"
grep -q "\"react-native-webos\": \"^$V\"" packages/@react-native-webos/template/template/package.json || fail "the template must depend on react-native-webos ^$V"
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

step "tests"
npm test --silent

step "pack"
OUT=$(mktemp -d)
for p in "${PKGS[@]}"; do (cd "$p" && npm pack --silent --pack-destination "$OUT" >/dev/null); done
ls -la "$OUT"
has() { grep -qx "package/$2" <<<"$(tar -tzf "$OUT/$1")"; } # (a listing read in full: pipefail)
for t in react-native-webos-template react-native-webos-cli react-native-webos; do
  has "$t-$V.tgz" LICENSE || fail "$t-$V.tgz has no LICENSE"
done
has "react-native-webos-$V.tgz" runtime/rnwebos-release || fail "no release runtime in the pack"
has "react-native-webos-$V.tgz" THIRD_PARTY_NOTICES.md || fail "no THIRD_PARTY_NOTICES.md in the pack"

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
  'react-native-webos': {access: \$all, publish: \$all}
  '@react-native-webos/*': {access: \$all, publish: \$all}
  '**': {access: \$all, proxy: npmjs}
listen: 127.0.0.1:4873
max_body_size: 100mb
log: {type: stdout, format: pretty, level: error}
YAML
setsid npx --yes verdaccio@6 --config "$OUT/registry/config.yaml" >"$OUT/registry/log" 2>&1 &
REG_PID=$!
trap 'kill -- -$REG_PID 2>/dev/null' EXIT   # its whole process group
until curl -s "$REG/-/ping" >/dev/null; do sleep 1; done
TOKEN=$(curl -s -X PUT -H 'content-type: application/json' -d "{\"name\":\"check$$\",\"password\":\"check-$$-$RANDOM\"}" \
  "$REG/-/user/org.couchdb.user:check$$" | node -pe 'JSON.parse(require("fs").readFileSync(0)).token')
printf 'registry=%s/\n//127.0.0.1:4873/:_authToken=%s\n' "$REG" "$TOKEN" > "$OUT/registry/npmrc"
for t in react-native-webos-template react-native-webos-cli react-native-webos; do
  npm publish --userconfig "$OUT/registry/npmrc" "$OUT/$t-$V.tgz" >/dev/null
done
APP=$OUT/SmokeApp
(cd "$OUT" && npm_config_userconfig="$OUT/registry/npmrc" npx --yes react-native-webos init SmokeApp --id org.reactnative.webos.smoke >/dev/null)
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

if [ "$PUBLISH" != "--publish" ]; then
  echo; echo "release $V checks passed. Publish with: scripts/release.sh --publish"
  exit 0
fi

step "publish $V"
npm whoami >/dev/null || fail "not logged in to npm: npm login"
for p in "${PKGS[@]}"; do (cd "$p" && npm publish); done
git tag -a "v$V" -m "react-native-webos $V"
echo; echo "published $V and tagged v$V: git push origin main v$V"
