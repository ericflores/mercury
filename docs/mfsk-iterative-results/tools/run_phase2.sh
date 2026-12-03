#!/bin/bash
# Phase 2: the modem loop with other tone metrics (lm25, lm50: the steady
# metric; ad25, ag25: a Rician metric with K estimated per read) on the
# reads.  Usage: run_phase2.sh OUTDIR main|fresh
#   main:  the bench's points and seeds (the reads of run_reads.sh) but CCIR
#          Poor -11.92 (no metric crosses 50 % there), plus AWGN -13 (seeds
#          105 and 205, as the bench: the steady metric crosses 50 % below
#          -12.75 dB).
#   fresh: new seeds at the same points, the steady and the global-K metric
#          only (MITER_PHASE2=3): the check of the one chosen after an
#          exploration on 60 trials of three main points.
set -e
R=$(cd "$(dirname "$0")/../../.." && pwd)
B=${B:-$R/utils/mfsk_iter_bench}
mkdir -p "$1" && cd "$1"
if [ "$2" = fresh ]; then
  P=3
  LIST="awgn -13 900 405
ccir-poor -14.9 550 423
itur-mdv -14.9 620 434
awgn -12.75 1100 404
ccir-poor -15.9 450 422
itur-mdv -15.9 500 433
awgn -12.5 920 403
ccir-poor -16.9 400 421
itur-mdv -16.9 400 432
awgn -12.25 600 402
itur-mdv -17.9 350 431"
else
  P=1
  LIST="awgn -13 900 105
itur-mdv -14.9 500 134
ccir-poor -14.9 550 123
awgn -13 900 205
awgn -12.75 1100 104
itur-mdv -15.9 420 133
ccir-poor -15.9 450 122
awgn -12.5 800 103
itur-mdv -16.9 400 132
ccir-poor -16.9 400 121
awgn -12.25 600 102
itur-mdv -17.9 350 131
awgn -12 500 101
awgn -12.5 120 203
itur-mdv -15.9 80 233
itur-mdv -14.9 120 234"
fi
echo "$LIST" | xargs -P 3 -L 1 bash -c 'MITER_PHASE2='$P' MITER_REF=0 MITER_CTRL=4 '$B' reads $0 $1 $2 $3 ${0}_${1}_s$3.tsv > ${0}_${1}_s$3.log 2>&1'
