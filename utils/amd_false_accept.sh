#!/bin/bash
# amd_false_accept.sh -- the false-accept measurement of the recovery of
# failed control frames (known bits, the decode chain), run on this x86-64
# Linux desktop (AMD or Intel), then the result uploaded to the fork's
# bench-results branch.  docs/FALSE-ACCEPT-FINDINGS.md.
#
#   curl -sL https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils/amd_false_accept.sh -o amd_false_accept.sh && bash amd_false_accept.sh
#
# Optional: bash amd_false_accept.sh [ATTEMPTS a row, default 1000000]
# [processes at a time, default every processor, never fewer than half]
# [stages, default "llr burst floor"].  The rows are independent and
# CPU-bound and none of them measures time against another, so every
# processor is the right number; give a smaller one to keep the desktop
# usable.  Needs git, make, gcc and curl; pushing needs this machine's GitHub
# credentials (an SSH key, or HTTPS with a credential helper).  The result
# also stays in ~/mercury-false-accept-<host>-<date>.txt.
#
# At the default size this is about 35 core-hours (stage llr 25, burst 7,
# floor 3): some 2 to 3 hours on 16 processors.  "llr" alone answers the
# question for DATAC16; run it first if time is short:
#   bash amd_false_accept.sh 1000000 "" llr
set -u
RAW=https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils
N=${1:-1000000}; NP=$(nproc); J=${2:-$NP}; [ -z "$J" ] && J=$NP
HALF=$(( (NP + 1) / 2 )); [ "$J" -lt "$HALF" ] && J=$HALF
STAGES=${3:-llr burst floor}
NAME=false-accept-$(hostname -s)-$(date -u +%Y%m%d-%H%M).txt
OUT=$HOME/mercury-$NAME
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
curl -fsSL "$RAW/false_accept_run.sh" -o "$W/run.sh" && curl -fsSL "$RAW/bench_upload.sh" -o "$W/up.sh" || { echo "download failed"; exit 1; }
echo "Running ($N failed frames a row, $J of $NP processors, stages: $STAGES); this takes hours. Output: $OUT"
echo "Progress: tail -f $OUT   (rows are written when a stage ends)"
bash "$W/run.sh" "$OUT" "$N" "$J" "$STAGES"
grep -E "^SUM|ALL DONE" "$OUT"
bash "$W/up.sh" "$OUT" "$NAME"
