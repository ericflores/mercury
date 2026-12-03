#!/bin/bash
# The OSD gate's measurement (docs/OSD-CHAIN-FINDINGS.md, "The OSD gate").
#   run_dump.sh OUTDIR [SEEDSET]  -- KB_DUMP rows: per failed packet, every
#       hypothesis (the station's, the nothing-known attempt, and the wrong
#       hypotheses of the controls) through a chain of its own, gate off.
#       SEEDSET 1 (default): the seeds the gate was chosen on (run_bench.sh's),
#       500 bursts a row; 2: fresh seeds, 400 bursts a row (the check).
#   run_gate.sh: the run_bench.sh rows with the gate off and on.
# Analysis: python3 crit.py OUTDIR; python3 policy.py OUTDIR;
#           python3 gate.py OUTDIR 270 260 250 240
cd "$(dirname "$0")/../../.." || exit 1
OUT=${1:?outdir}; SET=${2:-1}; mkdir -p "$OUT"
if [ "$SET" = 1 ]; then N=500; P="awgn -12 1012|awgn -13 1013|ccir-poor -18 2018|ccir-poor -16 2016"
else N=400; P="awgn -12 5012|awgn -13 5013|ccir-poor -18 6018|ccir-poor -16 6016"; fi
IFS='|'; for a in $P; do IFS=' '; for t in accept status disconnect poll req call; do set -- $a; echo "$1 $2 $3 $t"; done; done |
  xargs -P "${JOBS:-4}" -L 1 bash -c 'KB_DUMP='"$OUT"'/$1_$2_$4.txt utils/kb_bench chain $1 $2 '"$N"' $3 $4 > '"$OUT"'/$1_$2_$4.out 2>&1' _
