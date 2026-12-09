#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds libass (ISC) and what it needs - FreeType (FTL), HarfBuzz (MIT) and FriBidi (LGPL-2.1-or-later) -
# for the TV, as static libraries in native/ass. It draws ASS subtitles.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
sdk=${WEBOS_SDK:-$HOME/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot}
work=$root/build/ass prefix=$root/native/ass host=arm-webos-linux-gnueabi
mkdir -p "$work"
rm -rf "$prefix"
export CFLAGS="-O2 -fPIC -ffunction-sections -fdata-sections -march=armv7-a -mfpu=neon -mfloat-abi=softfp -mthumb -ffile-prefix-map=$work=."
export CXXFLAGS="$CFLAGS" PATH="$sdk/bin:$PATH"
export PKG_CONFIG=${PKG_CONFIG:-/usr/bin/pkg-config} PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig" PKG_CONFIG_PATH="" PKG_CONFIG_SYSROOT_DIR=""

fetch() { # name-version url checksum
  local archive=$work/$1.tar.xz
  [ -f "$archive" ] || curl -fL --retry 5 "$2" -o "$archive"
  echo "$3  $archive" | sha256sum --check
  rm -rf "${work:?}/$1" && mkdir "$work/$1" && tar -xf "$archive" -C "$work/$1" --strip-components=1
  cd "$work/$1"
}

fetch freetype-2.14.3 https://download.savannah.gnu.org/releases/freetype/freetype-2.14.3.tar.xz 36bc4f1cc413335368ee656c42afca65c5a3987e8768cc28cf11ba775e785a5f
./configure --host=$host --prefix="$prefix" --disable-shared --enable-static --with-{png,bzip2,brotli,harfbuzz,zlib}=no
make -j"$(nproc)" && make install

fetch fribidi-1.0.18 https://github.com/fribidi/fribidi/releases/download/v1.0.18/fribidi-1.0.18.tar.xz 1de5e8073d035388b71d0b2d452b1da1f8caeea8a7702997b401fe1b6250727f
./configure --host=$host --prefix="$prefix" --disable-shared --enable-static --disable-debug
make -C lib -j"$(nproc)" && make -C lib install && make install-pkgconfigDATA

fetch harfbuzz-15.2.0 https://github.com/harfbuzz/harfbuzz/releases/download/15.2.0/harfbuzz-15.2.0.tar.xz e2ec49090744383cdbe7df808c1cedaafba06a97be8dc4211fe546ba585f12cb
$host-g++ $CXXFLAGS -std=c++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics -DHAVE_PTHREAD=1 -DHAVE_FREETYPE=1 -I"$prefix/include/freetype2" -c src/harfbuzz.cc -o harfbuzz.o
$host-ar rcs "$prefix/lib/libharfbuzz.a" harfbuzz.o
mkdir -p "$prefix/include/harfbuzz" && cp src/hb*.h "$prefix/include/harfbuzz"
cat > "$prefix/lib/pkgconfig/harfbuzz.pc" <<PC
Name: harfbuzz
Description: text shaping
Version: 15.2.0
Cflags: -I$prefix/include/harfbuzz
Libs: -L$prefix/lib -lharfbuzz -lfreetype -lstdc++ -lm -lpthread
PC

fetch libass-0.17.5 https://github.com/libass/libass/releases/download/0.17.5/libass-0.17.5.tar.xz 2dca25c0e0c837ddf00b52011b3f82cac1e4ddd3ad018227806b0c2288864acc
./configure --host=$host --prefix="$prefix" --disable-shared --enable-static --disable-fontconfig --disable-libunibreak --disable-require-system-font-provider --disable-asm
make -j"$(nproc)" && make install
