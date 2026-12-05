#!/bin/bash
# Every test on each VM (inside the beanjar container). Beanjar starts one video playback per boot
# (its limit 2), and the compat suite plays one too, so two boots:
#   boot 1: install hello, compat and showcase;
#     catalogue  hello: first frame, alive 45 s later (images, Luna, animation)
#     video      the same launch: OK on a card, OK on Play, 50 s, NDL media events
#   boot 2:
#     keyboard   hello {"screen":"input"}: the autoFocus input shows the TV keyboard panel, no crash
#     compat     the library suite's own "COMPAT SUMMARY n/m pass" (+ each FAIL)
#     showcase   first frame, alive 40 s later
# Usage: matrix.sh DIR-WITH-IPKS VM...   Results: $RESULTS (default ~/rnall)/<vm>/ and summary.tsv
dir=$1; shift
res=${RESULTS:-$HOME/rnall}; mkdir -p "$res"
H=$(dirname "$0")/vm-helper.sh
HELLO=org.reactnative.webos.hello COMPAT=org.reactnative.webos.compat SHOW=org.reactnative.webos.showcase
vm_do() { local vm=$1 t=$2; shift 2; ( for kv in "$@"; do printf "%s='%s'\n" "${kv%%=*}" "${kv#*=}"; done; cat $H ) | timeout "$t" beanjar shell "$vm" -- sh -s 2>/dev/null; }
row() { echo -e "$1" | tee -a $res/summary.tsv; }
for vm in "$@"; do
  out=$res/$vm; rm -rf "$out"; mkdir -p "$out"; t0=$SECONDS
  boot() { # fresh boot, wait for the app manager (+45 s to settle)
    local t=$SECONDS
    beanjar list | grep -qE "^$vm +Running" && { beanjar stop "$vm" >/dev/null 2>&1 || beanjar stop "$vm" --force >/dev/null 2>&1; }
    beanjar start "$vm" >>"$out/start.log" 2>&1 || return 1
    while (( SECONDS - t < 2400 )); do
      vm_do "$vm" 30 ACTION=ready | grep -q ready && { sleep 45; return 0; }
      beanjar list | grep -qE "^$vm +(Running|Starting)" || return 1
      sleep 20
    done
    return 1
  }
  boot || { row "$vm\tNOT-READY\t$((SECONDS - t0))s\t$(tail -1 $out/start.log)"; beanjar stop "$vm" --force >/dev/null 2>&1; continue; }
  boot=$((SECONDS - t0)); inst=""
  for app in $HELLO $COMPAT $SHOW; do
    base64 -w0 "$dir/${app}_0.1.0_arm.ipk" | timeout 300 beanjar shell "$vm" -- sh -c "base64 -d > /tmp/$app.ipk" >/dev/null 2>&1
    r=$(vm_do "$vm" 180 ACTION=install APP=$app | head -1)
    case "$r" in *'"installed"'*) inst="$inst+";; *) inst="$inst-"; echo "$app: $r" >> "$out/install.log";; esac
  done
  vm_do "$vm" 30 ACTION=release > "$out/release.txt"
  run() { # app name params secs: launch, wait, keep the log, alive?, screenshot, close
    vm_do "$vm" 60 ACTION=launch APP=$1 "PARAMS=$3" >/dev/null; sleep $4
    vm_do "$vm" 60 ACTION=log APP=$1 > "$out/$2.log"; vm_do "$vm" 30 ACTION=alive APP=$1 >> "$out/$2.log"
    timeout 90 beanjar screenshot "$vm" "$out/$2.png" >/dev/null 2>&1
  }
  ok() { grep -q "$2" "$out/$1.log" && echo yes || echo no; }
  alive() { grep -q '^ALIVE' "$out/$1.log" && echo alive || echo DEAD; }
  # boot 1: catalogue, then video in the same launch
  vm_do "$vm" 60 ACTION=launch APP=$HELLO PARAMS={} >/dev/null; sleep 45
  vm_do "$vm" 60 ACTION=log APP=$HELLO > "$out/catalogue.log"; vm_do "$vm" 30 ACTION=alive APP=$HELLO >> "$out/catalogue.log"
  timeout 90 beanjar screenshot "$vm" "$out/catalogue.png" >/dev/null 2>&1
  cat="frame=$(ok catalogue 'first frame'),$(alive catalogue)"
  vm_do "$vm" 60 ACTION=keys "KEYS=ok ok" >/dev/null; sleep 50
  vm_do "$vm" 60 ACTION=log APP=$HELLO > "$out/video.log"; vm_do "$vm" 30 ACTION=alive APP=$HELLO >> "$out/video.log"
  timeout 90 beanjar screenshot "$vm" "$out/video.png" >/dev/null 2>&1
  ev=$(grep -c '^\[media\] slot .* event' "$out/video.log")
  vid="events=$ev,playing=$(grep '^\[media\] slot .* event' "$out/video.log" | grep -q playing && echo yes || echo no),$(alive video)"
  # boot 2
  boot2=ok; boot || boot2=NOT-READY
  kb=- comp=- fails= show=-
  if [ $boot2 = ok ]; then
  # keyboard
  run $HELLO keyboard '{"screen":"input"}' 25
  if grep -q 'panel state 1' "$out/keyboard.log"; then kb="panel-up"
  elif grep -q 'show (support' "$out/keyboard.log"; then kb="sdl-fallback"
  elif grep -q 'keyboard\] show' "$out/keyboard.log"; then kb="shown-no-panel"
  else kb="no-show"; fi
  grep -qE 'error [0-9]+:|SIGSEGV' "$out/keyboard.log" && kb="$kb,PROTOCOL-ERROR"
  kb="$kb,$(alive keyboard)"
  vm_do "$vm" 30 ACTION=close APP=$HELLO
  # compat suite: wait for its summary (at most 240 s)
  vm_do "$vm" 60 ACTION=launch APP=$COMPAT PARAMS={} >/dev/null
  for i in $(seq 24); do sleep 10; vm_do "$vm" 60 ACTION=log APP=$COMPAT > "$out/compat.log"; grep -q 'COMPAT SUMMARY' "$out/compat.log" && break; done
  vm_do "$vm" 30 ACTION=alive APP=$COMPAT >> "$out/compat.log"
  timeout 90 beanjar screenshot "$vm" "$out/compat.png" >/dev/null 2>&1
  comp=$(grep -o 'COMPAT SUMMARY [0-9/]* pass' "$out/compat.log" | tail -1 | cut -d' ' -f3); comp=${comp:-none}
  fails=$(grep -o 'COMPAT .* FAIL' "$out/compat.log" | sed 's/^COMPAT //; s/ FAIL$//; s/react-native-//; s/ (.*//' | sort -u | paste -sd, -)
  vm_do "$vm" 30 ACTION=close APP=$COMPAT
  # showcase
  run $SHOW showcase '{}' 40
  show="frame=$(ok showcase 'first frame'),$(alive showcase)"
  vm_do "$vm" 30 ACTION=close APP=$SHOW
  fi
  row "$vm\tinstall=$inst\tcatalogue=$cat\tkeyboard=$kb\tcompat=$comp${fails:+ FAIL:$fails}\tshowcase=$show\tvideo=$vid\tboot2=$boot2 boot=${boot}s total=$((SECONDS - t0))s"
  beanjar stop "$vm" >/dev/null 2>&1 || beanjar stop "$vm" --force >/dev/null 2>&1
done
