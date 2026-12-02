#!/bin/bash
# Cliff search: 40 trials a point, no controls, every schedule.
cd "$(dirname "$0")/../cliff"
B=../tools/bicm_bench
{
for x in -11.5 -12 -12.5 -13; do echo "awgn $x 40 11"; done
for x in -19.9 -17.9 -15.9 -13.9; do echo "ccir-poor $x 40 12"; done
for x in -19.9 -17.9 -15.9 -13.9; do echo "itur-mdv $x 40 13"; done
} | xargs -P 2 -L 1 bash -c 'BICM_CTRL=0 BICM_OSD800=100000 '$B' run $0 $1 $2 $3 data ${0}_${1}_s$3.tsv > ${0}_${1}_s$3.log 2>&1'
