#!/usr/bin/env bash
# Fetches React Native, Hermes and RN's native third-party deps into third_party/, laid out the way
# RN's own CMake shims (ReactAndroid/src/main/jni/third-party/*) and the Fantom tester expect.
# Mirrors the Gradle tasks prepareBoost/prepareGlog/prepareGflags/... without needing Gradle or Android.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
RN_TAG=${RN_TAG:-v0.88.1}
TP=$ROOT/third_party
RN=$TP/react-native
DL=$TP/deps/downloads
OUT=$TP/deps/third-party
mkdir -p "$DL" "$OUT"

[ -d "$RN/.git" ] || git clone --depth 1 --branch "$RN_TAG" https://github.com/facebook/react-native.git "$RN"
PKG=$RN/packages/react-native
# Our (small, tracked) changes to upstream React Native: patches/react-native/*.patch
for p in "$ROOT"/patches/react-native/*.patch; do
  [ -e "$p" ] || continue
  if git -C "$RN" apply --reverse --check "$p" 2>/dev/null; then continue; fi   # already applied
  git -C "$RN" apply "$p" && echo "applied $(basename "$p")"
done
JNI3P=$PKG/ReactAndroid/src/main/jni/third-party
FANTOM3P=$RN/private/react-native-fantom/tester/third-party
ver() { grep -E "^$1 *=" "$PKG/gradle/libs.versions.toml" | sed -E 's/.*"(.*)"/\1/'; }
BOOST=$(ver boost) DC=$(ver doubleconversion) FF=$(ver fastFloat) FMT=$(ver fmt) FOLLY=$(ver folly)
GLOG=$(ver glog) GFLAGS=$(ver gflags) NLJ=$(ver nlohmannjson)
HERMES_TAG=$(cat "$PKG/sdks/.hermesv1version")

get() { [ -s "$DL/$2" ] || curl -fL --retry 5 -o "$DL/$2.part" "$1" && mv -f "$DL/$2.part" "$DL/$2" 2>/dev/null || true; [ -s "$DL/$2" ]; }
get "https://archives.boost.io/release/${BOOST//_/.}/source/boost_${BOOST}.tar.gz" boost.tgz
get "https://github.com/google/double-conversion/archive/v$DC.tar.gz" dc.tgz
get "https://github.com/fastfloat/fast_float/archive/v$FF.tar.gz" ff.tgz
get "https://github.com/fmtlib/fmt/archive/$FMT.tar.gz" fmt.tgz
get "https://github.com/facebook/folly/archive/v$FOLLY.tar.gz" folly.tgz
get "https://github.com/google/glog/archive/v$GLOG.tar.gz" glog.tgz
get "https://github.com/gflags/gflags/archive/v$GFLAGS.tar.gz" gflags.tgz
get "https://github.com/nlohmann/json/archive/v$NLJ.tar.gz" nlj.tgz
get "https://github.com/facebook/hermes/tarball/$HERMES_TAG" hermes.tgz
# ICU's public C headers, for Hermes's Intl: the runtime calls the TV's own ICU through a bridge
# (ReactWebOS/src/intl/IcuBridge.cpp), compiled against these
ICU=74.2
get "https://github.com/unicode-org/icu/releases/download/release-${ICU//./-}/icu4c-${ICU//./_}-src.tgz" icu.tgz

# Hermes source (flattened)
if [ ! -f "$TP/hermes/CMakeLists.txt" ]; then
  mkdir -p "$TP/hermes"; tar -xzf "$DL/hermes.tgz" -C "$TP/hermes" --strip-components=1
fi
# Our (small, tracked) changes to Hermes: patches/hermes/*.patch
for p in "$ROOT"/patches/hermes/*.patch; do
  [ -e "$p" ] || continue
  if patch -d "$TP/hermes" -p1 -R --dry-run -s -f < "$p" >/dev/null 2>&1; then continue; fi   # already applied
  patch -d "$TP/hermes" -p1 -s < "$p" && echo "applied $(basename "$p")"
done
# Tencent's MMKV core (BSD-3-Clause), for react-native-mmkv's webOS native module
# (packages/react-native-webos/modules/react-native-mmkv): the version its Android build pins
MMKV=2.4.1
get "https://github.com/Tencent/MMKV/archive/refs/tags/v$MMKV.tar.gz" mmkv.tgz
if [ ! -f "$TP/mmkv/.done" ] || [ "$(cat "$TP/mmkv/.done")" != "$MMKV" ]; then
  rm -rf "$TP/mmkv"; mkdir -p "$TP/mmkv"
  tar -xzf "$DL/mmkv.tgz" -C "$TP/mmkv" --strip-components=1 "MMKV-$MMKV/Core" "MMKV-$MMKV/LICENSE.TXT"
  echo "$MMKV" > "$TP/mmkv/.done"
fi

# ThorVG (MIT): Lottie rendering for lottie-react-native's webOS view, built as libthorvg.so
# (packages/react-native-webos/modules/thorvg) and loaded by the runtime when an app has one
THORVG=1.1.4
get "https://github.com/thorvg/thorvg/archive/refs/tags/v$THORVG.tar.gz" thorvg.tgz
if [ ! -f "$TP/thorvg/.done" ] || [ "$(cat "$TP/thorvg/.done")" != "$THORVG" ]; then
  rm -rf "$TP/thorvg"; mkdir -p "$TP/thorvg"
  tar -xzf "$DL/thorvg.tgz" -C "$TP/thorvg" --strip-components=1 "thorvg-$THORVG/src" "thorvg-$THORVG/inc" "thorvg-$THORVG/LICENSE"
  echo "$THORVG" > "$TP/thorvg/.done"
fi
# Our changes to ThorVG: patches/thorvg/*.patch
for p in "$ROOT"/patches/thorvg/*.patch; do
  [ -e "$p" ] || continue
  if patch -d "$TP/thorvg" -p1 -R --dry-run -s -f < "$p" >/dev/null 2>&1; then continue; fi   # already applied
  patch -d "$TP/thorvg" -p1 -s < "$p" && echo "applied $(basename "$p")"
done

# SQLite (public domain): the amalgamation, built into expo-sqlite's webOS native module
# (packages/react-native-webos/modules/expo-sqlite); the version expo-sqlite 58 bundles. The TVs'
# own libsqlite3 is too old (3.7 on webOS 1-3, 3.23 on webOS 6) and has no sessions or serialize.
SQLITE=3530300 SQLITE_YEAR=2026
get "https://www.sqlite.org/$SQLITE_YEAR/sqlite-amalgamation-$SQLITE.zip" sqlite.zip
if [ ! -f "$TP/sqlite/.done" ] || [ "$(cat "$TP/sqlite/.done")" != "$SQLITE" ]; then
  rm -rf "$TP/sqlite"; mkdir -p "$TP/sqlite"
  unzip -q -j -o "$DL/sqlite.zip" "sqlite-amalgamation-$SQLITE/sqlite3.c" "sqlite-amalgamation-$SQLITE/sqlite3.h" -d "$TP/sqlite"
  echo "$SQLITE" > "$TP/sqlite/.done"
fi

# ICU headers: common/unicode and i18n/unicode -> third_party/icu/include/unicode
if [ ! -f "$TP/icu/.done" ]; then
  rm -rf "$TP/icu"; mkdir -p "$TP/icu/include/unicode"; T=$(mktemp -d)
  tar -xzf "$DL/icu.tgz" -C "$T" icu/source/common/unicode icu/source/i18n/unicode icu/LICENSE
  cp "$T"/icu/source/common/unicode/*.h "$T"/icu/source/i18n/unicode/*.h "$TP/icu/include/unicode/"
  cp "$T/icu/LICENSE" "$TP/icu/"; rm -rf "$T"; echo "$ICU" > "$TP/icu/.done"
fi

x() { rm -rf "$OUT/$1"; mkdir -p "$OUT/$1"; }   # fresh output dir

# boost: headers only + RN's CMakeLists + asm
if [ ! -d "$OUT/boost/boost_$BOOST" ]; then
  x boost; tar -xzf "$DL/boost.tgz" -C "$OUT/boost" "boost_$BOOST/boost"
  cp -r "$JNI3P/boost/CMakeLists.txt" "$JNI3P/boost/asm" "$OUT/boost/"
fi
# double-conversion, fast_float, fmt: strip version dir + RN CMakeLists
for p in "dc:double-conversion" "ff:fast_float" "fmt:fmt"; do
  k=${p%%:*} n=${p#*:}
  if [ ! -f "$OUT/$n/.done" ]; then
    x "$n"; tar -xzf "$DL/$k.tgz" -C "$OUT/$n" --strip-components=1
    cp "$JNI3P/$n/CMakeLists.txt" "$OUT/$n/"
    # PrepareDoubleConversion: src/** is flattened into double-conversion/
    if [ "$n" = double-conversion ]; then
      rm -rf "$OUT/$n/double-conversion"; mv "$OUT/$n/src" "$OUT/$n/double-conversion"
    fi
    touch "$OUT/$n/.done"
  fi
done
# folly (Fantom's desktop CMakeLists, which builds folly_runtime)
if [ ! -f "$OUT/folly/.done" ]; then
  x folly; tar -xzf "$DL/folly.tgz" -C "$OUT/folly" --strip-components=1 "folly-$FOLLY/folly"
  cp "$FANTOM3P/folly/CMakeLists.txt" "$OUT/folly/"; touch "$OUT/folly/.done"
fi
# glog: substitute autoconf tokens in *.h.in like PrepareGlogTask
if [ ! -f "$OUT/glog/.done" ]; then
  x glog; tar -xzf "$DL/glog.tgz" -C "$OUT/glog" "glog-$GLOG/src"
  cp "$JNI3P/glog/CMakeLists.txt" "$JNI3P/glog/config.h" "$OUT/glog/"
  find "$OUT/glog" -name '*.h.in' | while read -r f; do
    sed -e 's/@ac_cv_have_unistd_h@/1/g; s/@ac_cv_have_stdint_h@/1/g; s/@ac_cv_have_systypes_h@/1/g; s/@ac_cv_have_inttypes_h@/1/g' \
        -e 's/@ac_cv_have_libgflags@/0/g; s/@ac_google_start_namespace@/namespace google {/g; s/@ac_cv_have_uint16_t@/1/g' \
        -e 's/@ac_cv_have_u_int16_t@/1/g; s/@ac_cv_have___uint16@/0/g; s/@ac_google_end_namespace@/}/g' \
        -e 's/@ac_cv_have___builtin_expect@/1/g; s/@ac_google_namespace@/google/g' \
        -e 's/@ac_cv___attribute___noinline@/__attribute__ ((noinline))/g; s/@ac_cv___attribute___noreturn@/__attribute__ ((noreturn))/g' \
        -e 's/@ac_cv___attribute___printf_4_5@/__attribute__((__format__ (__printf__, 4, 5)))/g' "$f" > "$(dirname "$f")/$(basename "$f" .in)"
  done
  # PrepareGlogTask flattens the generated headers next to CMakeLists
  for h in $(find "$OUT/glog/glog-$GLOG/src" -path '*/windows' -prune -o -name '*.h' -print); do cp --update=none "$h" "$OUT/glog/" ; done
  rm -f "$OUT/glog/glog-$GLOG/src/config.h"   # RN's config.h (next to CMakeLists) must win
  cp "$JNI3P/glog/config.h" "$OUT/glog/config.h"
  mkdir -p "$OUT/glog/exported/glog"
  for h in stl_logging.h logging.h raw_logging.h vlog_is_on.h; do cp "$OUT/glog/$h" "$OUT/glog/exported/glog/"; done
  cp "$OUT/glog/glog-$GLOG/src/glog/log_severity.h" "$OUT/glog/exported/glog/"
  touch "$OUT/glog/.done"
fi
# gflags: like PrepareGflagsTask
if [ ! -f "$OUT/gflags/.done" ]; then
  x gflags; T=$(mktemp -d); tar -xzf "$DL/gflags.tgz" -C "$T" --strip-components=1
  mkdir -p "$OUT/gflags/gflags"; cp "$T"/src/*.h "$T"/src/*.cc "$OUT/gflags/gflags/"
  cp "$FANTOM3P/gflags/CMakeLists.txt" "$OUT/gflags/"
  sed -E 's/@GFLAGS_NAMESPACE@/gflags/g; s/@(HAVE_STDINT_H|HAVE_SYS_TYPES_H|HAVE_INTTYPES_H|GFLAGS_INTTYPES_FORMAT_C99)@/1/g; s/@([A-Z0-9_]+)@/1/g' "$T/src/gflags_declare.h.in" > "$OUT/gflags/gflags/gflags_declare.h"
  sed -E 's/^#cmakedefine/\/\/cmakedefine/' "$T/src/config.h.in" > "$OUT/gflags/gflags/config.h"
  sed -E 's/@ns@/google/g; s/@NS@/GOOGLE/g' "$T/src/gflags_ns.h.in" > "$OUT/gflags/gflags/gflags_google.h"
  sed -E 's/@GFLAGS_ATTRIBUTE_UNUSED@//g; s/@INCLUDE_GFLAGS_NS_H@/#include "gflags\/gflags_google.h"/g' "$T/src/gflags.h.in" > "$OUT/gflags/gflags/gflags.h"
  sed -E 's/@GFLAGS_NAMESPACE@/gflags/g' "$T/src/gflags_completions.h.in" > "$OUT/gflags/gflags/gflags_completions.h"
  rm -rf "$T"; touch "$OUT/gflags/.done"
fi
# nlohmann_json
if [ ! -f "$OUT/nlohmann_json/.done" ]; then
  x nlohmann_json; tar -xzf "$DL/nlj.tgz" -C "$OUT/nlohmann_json" --strip-components=1 "json-$NLJ/include" "json-$NLJ/src" 2>/dev/null || tar -xzf "$DL/nlj.tgz" -C "$OUT/nlohmann_json" --strip-components=1 "json-$NLJ/include"
  cp "$FANTOM3P/nlohmann_json/CMakeLists.txt" "$OUT/nlohmann_json/"; touch "$OUT/nlohmann_json/.done"
fi
# Declarations of LG's proprietary TV libraries (public domain), for the media / capture work:
# tv-native-apis (as used by hyperion-webos: AcbAPI, StarfishMediaAPIs, DILE, vtcapture, NDL
# directmedia) and webos-userland (AcbAPI, StarfishMediaAPIs, DILE, player-factory).
pin() { # name url commit
  [ -d "$TP/$1/.git" ] || git clone -q "$2" "$TP/$1"
  git -C "$TP/$1" fetch -q --depth 1 origin "$3" 2>/dev/null || true
  git -C "$TP/$1" checkout -q "$3"
}
pin tv-native-apis https://github.com/webosbrew/tv-native-apis.git 052b449aceabe3aa0eb5e90d02f3b11b4608a000
# Unicode bidi algorithm (UAX #9), Apache-2.0, compiled into the runtime
pin sheenbidi https://github.com/Tehreer/SheenBidi.git 67b6f9d1489fb9222a9f46bba12649d4e7e3bfef
pin webos-userland https://github.com/webosbrew/webos-userland.git 00a5f8721e15d5c10030b99b2f3e73e0c527bcce

echo "deps ready: RN $RN_TAG, Hermes $HERMES_TAG, boost $BOOST folly $FOLLY fmt $FMT glog $GLOG"
