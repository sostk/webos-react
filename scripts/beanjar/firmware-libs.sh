#!/usr/bin/env bash
# firmware-libs.sh VM OUT_DIR [LIB...]: copies the shared libraries the runtime and modules link
# (default list: their NEEDED entries) out of a Beanjar VM's firmware into OUT_DIR, symlinks
# followed, for scripts/check-symbols.py. Run inside the beanjar container. LG's libraries stay on
# this machine: nothing here is committed.
set -euo pipefail
vm=$1; out=$2; shift 2
libs=${*:-"libSDL2-2.0.so.0 libGLESv2.so.2 libluna-service2.so.3 libglib-2.0.so.0 libdl.so.2 libpthread.so.0 libfreetype.so.6 libm.so.6 libc.so.6 ld-linux.so.3 librt.so.1 libz.so.1"}
beanjar list | grep -qE "^$vm +Running" || beanjar start "$vm" >/dev/null 2>&1
until timeout 30 beanjar shell "$vm" -- true 2>/dev/null; do sleep 10; done
mkdir -p "$out"
for lib in $libs; do
  # the loader's search order, then anywhere under /usr (vendor libraries)
  path=$(timeout 60 beanjar shell "$vm" -- sh -c "for d in /lib /usr/lib /usr/local/lib; do [ -e \$d/$lib ] && { echo \$d/$lib; exit; }; done; find /usr -name $lib 2>/dev/null | head -1" 2>/dev/null | tr -d '\r')
  if [ -z "$path" ]; then echo "missing: $lib"; continue; fi
  timeout 120 beanjar shell "$vm" -- sh -c "cat \$(readlink -f $path 2>/dev/null || echo $path) | base64" 2>/dev/null | base64 -d > "$out/$lib"
  echo "$lib <- $path ($(stat -c %s "$out/$lib") bytes)"
done
