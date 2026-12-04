#!/bin/bash
# The loop on the other MFSK geometries it acts on, end to end, paired: the
# 2 kHz rung (mode 104) and the 500 Hz floor (mode 103), one point near
# each one's cliff on AWGN and on CCIR Poor (found with 30-60 trial probes
# of the reads mode).  Usage: run_modes.sh OUTDIR
set -e
R=$(cd "$(dirname "$0")/../../.." && pwd)
B=${B:-$R/utils/mfsk_iter_bench}
mkdir -p "$1" && cd "$1"
{
echo "104 awgn -9.5 200 11"
echo "103 awgn -15.25 120 13"
echo "104 ccir-poor -19.4 200 12"
echo "103 ccir-poor -13.4 120 14"
} | xargs -P ${P:-2} -L 1 bash -c 'MITER_MODE=$0 '$B' e2e $1 $2 $3 $4 m$0_${1}_${2}_s$4.tsv > m$0_${1}_${2}_s$4.log 2>&1'
