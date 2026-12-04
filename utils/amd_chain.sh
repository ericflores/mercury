#!/bin/bash
# amd_chain.sh -- the decode chain measured on this x86-64 Linux desktop
# (AMD or Intel), then the result uploaded to the fork's bench-results branch.
#
#   curl -sL https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils/amd_chain.sh -o amd_chain.sh && bash amd_chain.sh
#
# Optional: bash amd_chain.sh [N bursts a row, default 500] [parallel rows,
# default half the cores].  Needs git, make, gcc and curl; pushing needs this
# machine's GitHub credentials (an SSH key, or HTTPS with a credential helper).
# The result also stays in ~/mercury-chain-<host>-<date>.txt.
set -u
RAW=https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils
N=${1:-500}; J=${2:-$(( $(nproc) / 2 ))}; [ "$J" -lt 1 ] && J=1
NAME=chain-$(hostname -s)-$(date -u +%Y%m%d-%H%M).txt
OUT=$HOME/mercury-$NAME
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
curl -fsSL "$RAW/chain_bench_run.sh" -o "$W/run.sh" && curl -fsSL "$RAW/bench_upload.sh" -o "$W/up.sh" || { echo "download failed"; exit 1; }
echo "Running (N=$N, $J rows at a time); this takes a while. Output: $OUT"
bash "$W/run.sh" "$OUT" "$N" "$J"
tail -3 "$OUT"
bash "$W/up.sh" "$OUT" "$NAME"
