#!/usr/bin/env bash
# Creates the GitHub release for a version with the GitHub CLI (gh): the tag v<version>, the
# CHANGELOG.md section as the notes, and the three npm packs attached.
#
#   scripts/github-release.sh [--dry-run] [version]     version: default react-native-webos's
#
# Run by the release workflow (.github/workflows/release.yml) for a pushed v* tag; by hand it needs
# `gh auth login` and the tag (pushed first if GitHub doesn't have it yet). --dry-run prints the
# notes and the files and stops.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
fail() { echo "github-release: $*" >&2; exit 1; }
DRY=; [ "${1:-}" = "--dry-run" ] && { DRY=1; shift; }
V=${1:-$(node -p "require('./packages/react-native-webos/package.json').version")}
TAG=v$V

# the notes: CHANGELOG.md's "## <version>" section, without its heading
NOTES=$(awk -v v="## $V" '$0 == v {on = 1; next} on && /^## / {exit} on' CHANGELOG.md | sed -e '/./,$!d')
[ -n "$NOTES" ] || fail "CHANGELOG.md has no '## $V' section"
PRE=; [[ "$V" == 0.* || "$V" == *-* ]] && PRE=--prerelease    # before 1.0, and -rc/-beta versions

# the packs: $PACKS (a folder with the three .tgz, as published: the release workflow's), or packed
# here from the working tree
if [ -n "${PACKS:-}" ]; then
  OUT=$PACKS
else
  OUT=$(mktemp -d)
  for p in packages/@react-native-webos/template packages/@react-native-webos/cli packages/react-native-webos; do
    (cd "$p" && npm pack --silent --pack-destination "$OUT" >/dev/null)
  done
fi
FILES=("$OUT"/*.tgz)
[ ${#FILES[@]} -eq 3 ] || fail "expected the three packs in $OUT, found ${#FILES[@]}"

if [ -n "$DRY" ]; then
  echo "release $TAG ${PRE:-(not a prerelease)}"; echo "--- notes"; echo "$NOTES"; echo "--- files"; ls -la "${FILES[@]}"
  exit 0
fi

command -v gh >/dev/null || fail "the GitHub CLI isn't installed: https://cli.github.com"
gh auth status >/dev/null 2>&1 || fail "not logged in to GitHub: gh auth login"
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null || fail "no tag $TAG"
[ -n "${PACKS:-}" ] || [ "$(git rev-parse "$TAG^{commit}")" = "$(git rev-parse HEAD)" ] || echo "note: $TAG isn't HEAD; the packs are built from the working tree"
gh release view "$TAG" >/dev/null 2>&1 && fail "the release $TAG exists already: gh release view $TAG --web"
git ls-remote --exit-code --tags origin "$TAG" >/dev/null 2>&1 || git push origin "$TAG"

gh release create "$TAG" "${FILES[@]}" --verify-tag --title "react-native-webos $V" --notes "$NOTES" $PRE
gh release view "$TAG" --json url -q .url
