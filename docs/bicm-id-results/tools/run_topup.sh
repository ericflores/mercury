#!/bin/bash
# Top-ups to bring three main points over 300 reached frames (another seed:
# another noise and fading realisation, pooled with the first).
cd "$(dirname "$0")/../main"
B=../tools/bicm_bench
for p in "awgn -12.5 120 203" "itur-mdv -14.9 120 234" "itur-mdv -15.9 80 233"; do
  set -- $p
  BICM_CTRL=1 BICM_OSD800=1000000000 $B run $1 $2 $3 $4 data ${1}_${2}_s$4.tsv > ${1}_${2}_s$4.log 2>&1
done
