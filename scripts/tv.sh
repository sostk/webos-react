#!/usr/bin/env bash
# Talk to a rooted webOS TV over ssh (root, key auth). Address from $TV or the gitignored .tv-host.
#   tv.sh install out/app.ipk      install/upgrade an ipk (appinstalld)
#   tv.sh launch  <appId>          launch through the app manager (like the launcher tile)
#   tv.sh close   <appId>
#   tv.sh log     <appId>          show /tmp/<appId>.log written by the runtime
#   tv.sh shot    file.png [M]     screenshot of the panel output; M = DISPLAY (UI + video plane,
#                                  default) | VIDEO | GRAPHIC
#   tv.sh sh      'cmd'            run a shell command
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TV=${TV:-$(cat "$ROOT/.tv-host" 2>/dev/null || true)}
[ -n "$TV" ] || { echo "no TV configured: put its IP in .tv-host or set TV=" >&2; exit 1; }
KEY=${TV_KEY:-$HOME/.ssh/lg_webos}
SSH=(ssh -o LogLevel=ERROR -o ConnectTimeout=8 -i "$KEY" "root@$TV")
# luna-send needs a tty and, for appinstalld, the installer's caller id.
# Subscriptions (-i) never end on their own, so every call is bounded on the TV side.
luna() { "${SSH[@]}" "if timeout -t 1 true 2>/dev/null; then T='timeout -t'; else T=timeout; fi; \$T ${LUNA_TIMEOUT:-60} script -qc \"luna-send $1\" /dev/null"; }
cmd=${1:-}; shift || true
case "$cmd" in
  install)
    f=$1; n=$(basename "$f"); id=${n%%_*}
    scp -q -o LogLevel=ERROR -i "$KEY" "$f" "root@$TV:/tmp/$n"
    luna "-i -a com.webos.appInstallService luna://com.webos.appInstallService/dev/install '{\\\"id\\\":\\\"$id\\\",\\\"ipkUrl\\\":\\\"/tmp/$n\\\",\\\"subscribe\\\":true}'" \
      | tr -d '\r' | grep -m1 -E '"(installed|failed)"|errorText' || true
    "${SSH[@]}" "rm -f /tmp/$n" ;;
  launch) # launch APPID ['{"key":"value"}' launch parameters]
    params=${2:-'{}'}; params=${params//\"/\\\"}
    luna "-n 1 luna://com.webos.applicationManager/launch '{\\\"id\\\":\\\"$1\\\",\\\"params\\\":$params}'" | tr -d '\r' ;;
  close)  luna "-n 1 luna://com.webos.applicationManager/closeByAppId '{\\\"id\\\":\\\"$1\\\"}'" | tr -d '\r' ;;
  log)    "${SSH[@]}" "cat /tmp/$1.log" ;;
  shot)
    m=${2:-DISPLAY}
    "${SSH[@]}" "rm -f /tmp/rnw-shot.png; script -qc \"luna-send -n 1 luna://com.webos.service.capture/executeOneShot '{\\\"path\\\":\\\"/tmp/rnw-shot.png\\\",\\\"method\\\":\\\"$m\\\",\\\"format\\\":\\\"PNG\\\"}'\" /dev/null" >/dev/null
    scp -q -o LogLevel=ERROR -i "$KEY" "root@$TV:/tmp/rnw-shot.png" "$1" ;;
  sh)     "${SSH[@]}" "$@" ;;
  *) sed -n 2,9p "$0"; exit 1 ;;
esac
