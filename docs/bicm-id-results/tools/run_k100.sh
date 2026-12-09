#!/bin/bash
# The rate-1/16 code (BICM_CODE=1, modem and tool), data frames.
cd "$(dirname "$0")/../k100"
B=../tools/bicm_bench.main
for p in "awgn -14 1200 501" "ccir-poor -11.9 600 521" "itur-mdv -11.9 600 531"; do
  set -- $p
  BICM_CODE=1 BICM_CTRL=2 $B run $1 $2 $3 $4 data ${1}_${2}_s$4.tsv > ${1}_${2}_s$4.log 2>&1
done
