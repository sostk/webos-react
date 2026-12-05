# Runs INSIDE a webOS VM (piped through `beanjar shell VM -- sh -s`) for matrix.sh and only.sh. Env: ACTION, APP,
# PARAMS (launch parameters, JSON), KEYS (dev key FIFO names).
if timeout -t 1 true 2>/dev/null; then T="timeout -t"; else T=timeout; fi
luna() { $T "$1" script -qc "luna-send $2" /dev/null; }
alive() { for p in /proc/[0-9]*; do tr '\0' ' ' < $p/cmdline 2>/dev/null | grep -q "applications/$APP/rnwebos" && return 0; done; return 1; }
case "$ACTION" in
  ready)   luna 15 "-n 1 luna://com.webos.applicationManager/running '{}'" | grep -q returnValue.:true && echo ready ;;
  install) luna 120 "-i -a com.webos.appInstallService luna://com.webos.appInstallService/dev/install '{\"id\":\"$APP\",\"ipkUrl\":\"/tmp/$APP.ipk\",\"subscribe\":true}'" | grep -m1 -oE '"state":"(installed|install failed|failed)"|errorText":"[^"]*"'; rm -f /tmp/$APP.ipk ;;
  launch)  rm -f /tmp/$APP.log; P=$PARAMS
           luna 20 "-n 1 luna://com.webos.applicationManager/launch '{\"id\":\"$APP\",\"params\":$P}'" ;;
  close)   luna 20 "-n 1 luna://com.webos.applicationManager/closeByAppId '{\"id\":\"$APP\"}'" >/dev/null; sleep 3 ;;
  keys)    for k in $KEYS; do echo $k > /tmp/rnwebos-dev/keys; sleep 3; done ;;
  log)     grep -vE "HLunaService|^[IW][0-9]" /tmp/$APP.log 2>/dev/null ;;
  alive)   alive && echo ALIVE || echo DEAD ;;
  release) cat /etc/starfish-release 2>/dev/null ;;
esac
