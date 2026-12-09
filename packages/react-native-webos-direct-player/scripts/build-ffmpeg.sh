#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds FFmpeg (LGPL-2.1-or-later configuration) for the TV, as static libraries in native/ffmpeg.
# It reads containers, decodes sound the TV's decoder doesn't take (and encodes it as AC-3, which it
# does) and decodes subtitles. It decodes no video.
set -euo pipefail
version=9.0 checksum=7f607a00dd0d28a729d5a4811205812eef01cf6ef6155025febb6f36a9062d52
root=$(cd "$(dirname "$0")/.." && pwd)
sdk=${WEBOS_SDK:-$HOME/webos-ndk/arm-webos-linux-gnueabi_sdk-buildroot}
work=$root/build/ffmpeg
archive=$work/ffmpeg-$version.tar.xz

mkdir -p "$work"
[ -f "$archive" ] || curl -fL "https://ffmpeg.org/releases/ffmpeg-$version.tar.xz" -o "$archive"
echo "$checksum  $archive" | sha256sum --check
rm -rf "$work/src" && mkdir "$work/src" && tar -xf "$archive" -C "$work/src" --strip-components=1

parts=(
  # files, stream segments, subtitle files
  demuxer=matroska,mov,mpegts,mp3,aac,flac,ogg,wav,srt,webvtt,ass
  # video: only what is needed to pass it on to the TV's decoder
  parser=h264,hevc,vp9,av1 bsf=h264_mp4toannexb,hevc_mp4toannexb,extract_extradata
  # sound
  parser=aac,ac3,mpegaudio,opus,vorbis,flac,mlp,dca
  decoder=aac,ac3,eac3,mp3float,mp2float,opus,vorbis,flac,truehd,mlp,dca,pcm_s16le,pcm_s16be,pcm_s24le,pcm_s32le,pcm_f32le,pcm_bluray
  encoder=ac3
  # subtitles
  decoder=subrip,srt,ass,ssa,webvtt,movtext,text
  decoder=pgssub,dvdsub,dvbsub parser=dvdsub,dvbsub
  protocol=file
)
cd "$work/src"
./configure --prefix="$root/native/ffmpeg" --disable-everything "${parts[@]/#/--enable-}" \
  --disable-autodetect --enable-zlib --disable-network --disable-programs --disable-doc --disable-debug \
  --disable-avdevice --disable-avfilter --disable-swscale --enable-pic --enable-small \
  --enable-cross-compile --target-os=linux --arch=arm --cpu=cortex-a9 \
  --cross-prefix="$sdk/bin/arm-webos-linux-gnueabi-" --sysroot="$sdk/arm-webos-linux-gnueabi/sysroot" \
  --extra-cflags=-Dstatic_assert=_Static_assert # the TV's C library is older than C11
make -j"$(nproc)"
rm -rf "$root/native/ffmpeg"
make install
