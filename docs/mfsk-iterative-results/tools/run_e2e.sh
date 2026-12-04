#!/bin/bash
# End to end, paired (loop off and on, the same bursts, real receivers fed
# in nin() chunks): the bench's points and seeds, plus points above them to
# bracket the 50 % point of bursts sent (new seeds: awgn -11.5 s100, -11.75
# s99, ccir-poor -17.9 s125).  Usage: run_e2e.sh OUTDIR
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
echo "awgn -11.75 500 99"
echo "awgn -11.5 500 100"
echo "ccir-poor -17.9 400 125"
echo "awgn -12.5 120 203"
echo "itur-mdv -15.9 80 233"
echo "itur-mdv -14.9 120 234"
} | xargs -P 3 -L 1 bash -c ''$B' e2e $0 $1 $2 $3 ${0}_${1}_s$3.tsv > ${0}_${1}_s$3.log 2>&1'
