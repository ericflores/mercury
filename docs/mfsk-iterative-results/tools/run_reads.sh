#!/bin/bash
# The bench's points and seeds (docs/bicm-id-results/tools/run_main.sh and
# run_topup.sh) through `utils/mfsk_iter_bench reads`: the same bursts and
# the same reads as the bench, the stock decode, the bench's loop in double
# (rlsp25k, rlsp25r) and the modem's (it25, st+it25), a shuffled-symbol
# control on every reached frame.  Usage: run_reads.sh OUTDIR [extra env]
#   MITER_PHASE2=1 MITER_REF=0 run_reads.sh OUTDIR   -- phase 2 (metrics)
set -e
R=$(cd "$(dirname "$0")/../../.." && pwd)
B=${B:-$R/utils/mfsk_iter_bench}
mkdir -p "$1" && cd "$1"
{
echo "awgn -12.75 1100 104"
echo "ccir-poor -13.9 650 124"
echo "itur-mdv -14.9 500 134"
echo "awgn -12.5 800 103"
echo "ccir-poor -14.9 550 123"
echo "itur-mdv -15.9 420 133"
echo "awgn -12.25 600 102"
echo "ccir-poor -15.9 450 122"
echo "itur-mdv -16.9 400 132"
echo "awgn -12 500 101"
echo "ccir-poor -16.9 400 121"
echo "itur-mdv -17.9 350 131"
echo "awgn -12.5 120 203"
echo "itur-mdv -15.9 80 233"
echo "itur-mdv -14.9 120 234"
} | xargs -P 3 -L 1 bash -c 'MITER_CTRL=${MITER_CTRL:-1} '$B' reads $0 $1 $2 $3 ${0}_${1}_s$3.tsv > ${0}_${1}_s$3.log 2>&1'
