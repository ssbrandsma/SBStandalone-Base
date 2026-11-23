#!/bin/sh
# ABI gate for rg35xxh artifacts: AArch64 static musl, no interpreter, no
# shared dependencies, no undefined symbols, no System V IPC references in
# required execution paths (the StockOS 4.9 kernel returns ENOSYS).
set -eu
out=${1:-build-arm/rg35xxh}
readelf=${2:-readelf}
fail() { echo "verify-rg35xxh: $1" >&2; exit 1; }
for binary in sb-terminal-helper sbbase sbwebserver sbproxy sbvpn svgpngrenderer sbupnp sbbase-network sbwebserver-network sbmusic-session sbmusic-metadata-helper; do
  f="$out/$binary"
  case "$binary" in sbupnp|sbbase-network|sbwebserver-network|sbmusic-session|sbmusic-metadata-helper)
    if ! test -f "$f"; then continue; fi ;;
    *) test -x "$f" || fail "missing $binary" ;;
  esac
  "$readelf" -h "$f" | grep -q 'Class:.*ELF64' || fail "$binary is not ELF64"
  "$readelf" -h "$f" | grep -q 'Machine:.*AArch64' || fail "$binary is not AArch64"
  if "$readelf" -l "$f" | grep -q INTERP; then fail "$binary has an ELF interpreter"; fi
  if "$readelf" -d "$f" 2>/dev/null | grep -q NEEDED; then fail "$binary has shared dependencies"; fi
  if "$readelf" -Ws "$f" | grep -E 'GLOBAL.*UND'; then fail "$binary has undefined symbols"; fi
  if "$readelf" -Ws "$f" | grep -Ew 'semget|semop|semctl|shmget|shmat|shmctl|shmdt|msgget|msgsnd|msgrcv|msgctl' > /dev/null; then fail "$binary references System V IPC"; fi
done
echo "verify-rg35xxh: $out OK"
