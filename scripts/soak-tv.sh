#!/bin/sh
# Memory soak on the TV, through the dev key FIFO (dev builds), with the app already running:
#   scp scripts/soak-tv.sh root@TV:/tmp/ && ssh root@TV "setsid sh /tmp/soak-tv.sh MIN OUTDIR [APP] </dev/null >/dev/null 2>&1 &"
# APP hello (default; apps/tests launched with {"test":"catalogue","mem":true}): sweeps the home grid (every row across and
#   back, a card opened in each, so the image cache evicts and refetches).
# APP showcase (launched with {"test":"showcase"}): each cycle picks the next movie through the hero, plays it ~90 s
#   (seeks, a pause), then browses every photo row and opens a photo.
# Writes OUTDIR/samples (rss, anon, [heap], mappings, threads per cycle) and OUTDIR/smaps.N
# (Rss per mapping every 3 cycles). BusyBox: no fractional sleep (usleep), and detach with setsid.
MIN=${1:-15}; OUT=${2:-/tmp/soak}; APP=${3:-hello}; mkdir -p $OUT; rm -f $OUT/*
PID=$(pidof rnwebos | cut -d' ' -f1); echo "pid $PID" > $OUT/info
K=/tmp/rnwebos-dev/keys
snap() { # name: full smaps (anon regions: start-end, size, rss)
  awk '/^[0-9a-f]+-[0-9a-f]+ /{r=$1; p=$6} /^Rss:/{print r, $2, p}' /proc/$PID/smaps > $OUT/smaps.$1
}
nav() { # one sweep of the whole grid: every row across and back, opening a card in each
  [ "$APP" = showcase ] && { showcase; return; }
  for r in 1 2 3 4 5 6 7 8; do
    i=0; while [ $i -lt 23 ]; do echo right > $K; usleep 250000; i=$((i+1)); done
    echo ok > $K; usleep 1500000; echo back > $K; usleep 600000
    i=0; while [ $i -lt 23 ]; do echo left > $K; usleep 250000; i=$((i+1)); done
    echo down > $K; usleep 400000
  done
  for r in 1 2 3 4 5 6 7 8; do echo up > $K; usleep 300000; done
}
keys() { for k in "$@"; do echo $k > $K; usleep ${GAP:-400000}; done; }
nx() { i=0; while [ $i -lt $1 ]; do echo $2; i=$((i+1)); done; }
showcase() { # one cycle: a movie (the n-th, through the hero), then the photo rows
  # Open movies from the bottom (6 photo rows, then it: 6 up; above it only Continue watching, which
  # changes), its (n mod 7)-th card: the hero shows that movie
  GAP=250000 keys $(nx 14 down) $(nx 6 up) $(nx 8 left) $(nx $((n % 7)) right)
  keys $(nx 12 up) left left left ok; sleep 45                   # Play
  keys right right right; sleep 15; keys ok; sleep 5; keys ok; sleep 25; keys left; sleep 5
  keys back; sleep 3                                                 # back on Home, the card focused
  GAP=250000 keys $(nx 3 down)
  r=0; while [ $r -lt 6 ]; do GAP=250000 keys down $(nx 10 right); r=$((r+1)); done
  keys ok; sleep 4; keys back; sleep 2                               # a photo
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
