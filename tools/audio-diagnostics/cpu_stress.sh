#!/bin/sh
# Explicit, bounded test load. Does not change clocks, affinities or RT priorities.
set -eu
duration=${1:-30}
case "$duration" in ''|*[!0-9]*) exit 2;;esac
test "$duration" -ge 1 && test "$duration" -le 300
nice -n 19 sh -c 'while :; do :; done' &
load=$!
trap 'kill "$load" 2>/dev/null || :' EXIT
trap 'exit 130' HUP INT TERM
sleep "$duration"
