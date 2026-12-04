#!/bin/bash
# After the control-frame runs: the GENIE variant (tone SNR from the tones
# sent) on the same seeds -- the same frames -- as three main points.
cd "$(dirname "$0")/.."

# (started directly once the other job had finished)
R=$(pwd)
{
echo "genie awgn -12.5 800 103"
echo "genie ccir-poor -14.9 550 123"
echo "genie itur-mdv -15.9 420 133"
} | xargs -P 2 -L 1 bash -c 'cd $0 && BICM_GENIE=1 BICM_CTRL=0 BICM_OSD800=1000000000 '$R'/tools/bicm_bench.genie run $1 $2 $3 $4 data ${1}_${2}_s$4.tsv > ${1}_${2}_s$4.log 2>&1'
