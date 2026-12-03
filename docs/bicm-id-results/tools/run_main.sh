#!/bin/bash
# Main data-frame runs (K 800, the floor's code): every schedule, a
# shuffled-symbol control on every reached frame, real OSD-2 everywhere.
cd "$(dirname "$0")/../main"
B=../tools/bicm_bench
{
echo "awgn -13 900 105"; echo "awgn -13 900 205"
echo "awgn -12.75 1100 104"
echo "awgn -12.5 800 103"
echo "awgn -12.25 600 102"
echo "awgn -12 500 101"
echo "ccir-poor -13.9 650 124"
echo "ccir-poor -14.9 550 123"
echo "ccir-poor -15.9 450 122"
echo "ccir-poor -16.9 400 121"
echo "itur-mdv -14.9 500 134"
echo "itur-mdv -15.9 420 133"
echo "itur-mdv -16.9 400 132"
echo "itur-mdv -17.9 350 131"
} | xargs -P 2 -L 1 bash -c 'BICM_CTRL=1 BICM_OSD800=1000000000 '$B' run $0 $1 $2 $3 data ${0}_${1}_s$3.tsv > ${0}_${1}_s$3.log 2>&1'
