#!/bin/bash
# End to end with the K metric of phase 2 (not adopted): build the tool with
# ../phase2_k_metric.diff applied (git apply), which makes the K metric the
# loop's default, then run this; paired, at the points of run_e2e.sh that
# bracket the 50 % point of bursts sent, the same seeds (one seed a point).
# Compare with run_e2e.sh's output: tools/e2e_pair.py.  Usage:
# run_e2e_k.sh OUTDIR
set -e
R=$(cd "$(dirname "$0")/../../.." && pwd)
B=${B:-$R/utils/mfsk_iter_bench}
mkdir -p "$1" && cd "$1"
{
echo "awgn -12.5 800 103"
echo "ccir-poor -15.9 450 122"
echo "itur-mdv -15.9 420 133"
echo "awgn -12.25 600 102"
echo "ccir-poor -16.9 400 121"
echo "itur-mdv -16.9 400 132"
echo "awgn -12 500 101"
echo "ccir-poor -17.9 400 125"
echo "itur-mdv -17.9 350 131"
echo "awgn -11.75 500 99"
} | xargs -P ${P:-2} -L 1 bash -c ''$B' e2e $0 $1 $2 $3 ${0}_${1}_s$3.tsv > ${0}_${1}_s$3.log 2>&1'
