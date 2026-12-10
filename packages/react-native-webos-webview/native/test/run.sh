#!/bin/sh
# SPDX-License-Identifier: MIT
# test.cpp against server.py: run.sh <webview-test>
set -eu
dir=$(cd "$(dirname "$0")" && pwd)
fifo=$(mktemp -u) && mkfifo "$fifo"
python3 -I "$dir/server.py" > "$fifo" &
server=$!
trap 'kill $server 2>/dev/null; rm -f "$fifo"' EXIT
read -r port < "$fifo"
"$1" "http://127.0.0.1:$port"
