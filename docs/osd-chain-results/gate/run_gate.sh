#!/bin/bash
# The run_bench.sh rows (docs/osd-chain-results/flatbp/) with the OSD gate
# off and on, the same binary, the same seeds:
#   run_gate.sh OUTDIR ; then python3 cmp.py OUTDIR/off OUTDIR/on
cd "$(dirname "$0")/../../.." || exit 1
OUT=${1:?outdir}; mkdir -p "$OUT/off" "$OUT/on"
for g in 0 1; do
  for a in "awgn -12 1012" "awgn -13 1013" "ccir-poor -18 2018" "ccir-poor -16 2016"; do
    for t in accept status disconnect poll req call; do set -- $a; echo "$g $1 $2 $3 $t"; done
  done
done | xargs -P "${JOBS:-3}" -L 1 bash -c 'd=off; [ $0 = 1 ] && d=on; KB_OSD_GATE=$0 utils/kb_bench chain $1 $2 500 $3 $4 > '"$OUT"'/$d/$1_$2_$4.out 2>&1'
