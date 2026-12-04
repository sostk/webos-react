#!/bin/sh
# Memory soak on the TV (dev build of apps/hello running, launched with {"mem":true}):
#   scp scripts/soak-tv.sh root@TV:/tmp/ && ssh root@TV "setsid sh /tmp/soak-tv.sh 15 /tmp/soak </dev/null >/dev/null 2>&1 &"
# Sweeps the home grid through the dev key FIFO (every row across and back, a card opened in
# each, so the image cache evicts and refetches) and writes OUTDIR/samples (rss, anon, [heap],
# mappings, threads per sweep) and OUTDIR/smaps.N (Rss per mapping every 3 sweeps).
MIN=${1:-15}; OUT=${2:-/tmp/soak}; mkdir -p $OUT; rm -f $OUT/*
PID=$(pidof rnwebos | cut -d' ' -f1); echo "pid $PID" > $OUT/info
K=/tmp/rnwebos-dev/keys
snap() { # name: full smaps (anon regions: start-end, size, rss)
  awk '/^[0-9a-f]+-[0-9a-f]+ /{r=$1; p=$6} /^Rss:/{print r, $2, p}' /proc/$PID/smaps > $OUT/smaps.$1
}
nav() { # one sweep of the whole grid: every row across and back, opening a card in each
  for r in 1 2 3 4 5 6 7 8; do
    i=0; while [ $i -lt 23 ]; do echo right > $K; usleep 250000; i=$((i+1)); done
    echo ok > $K; usleep 1500000; echo back > $K; usleep 600000
    i=0; while [ $i -lt 23 ]; do echo left > $K; usleep 250000; i=$((i+1)); done
    echo down > $K; usleep 400000
  done
  for r in 1 2 3 4 5 6 7 8; do echo up > $K; usleep 300000; done
}
end=$(( $(date +%s) + MIN*60 )); n=0
snap 0
while [ $(date +%s) -lt $end ]; do
  nav; n=$((n+1))
  rss=$(awk '/VmRSS/{print $2}' /proc/$PID/status)
  anon=$(awk '/^[0-9a-f]+-[0-9a-f]+ /{p=$6} /^Rss:/{if(p=="") s+=$2} END{print s}' /proc/$PID/smaps)
  heap=$(awk '/^[0-9a-f]+-[0-9a-f]+ /{p=$6} /^Rss:/{if(p=="[heap]") s+=$2} END{print s}' /proc/$PID/smaps)
  nmap=$(wc -l < /proc/$PID/maps); thr=$(ls /proc/$PID/task | wc -l)
  echo "$n $(date +%s) rss=$rss anon=$anon heap=$heap maps=$nmap threads=$thr" >> $OUT/samples
  [ $((n % 3)) -eq 0 ] && snap $n
done
snap end
echo done >> $OUT/info
