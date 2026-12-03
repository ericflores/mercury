#!/bin/bash
# The sessions of docs/KNOWN-BITS-FLOOR-FINDINGS.md: for each seed, one
# session per variant, in order (ab_floor.sh); two of these ran side by side.
#   ab_sessions.sh none -5.5 64 sessions.txt off,on 1 2 ... 20
#   ab_sessions.sh ccir-poor -8 64 sessions.txt off,on 101 ... 120
#   ab_sessions.sh ccir-poor -8 64 sessions.txt onA,onB 101 ... 110
fad=$1; no=$2; pb=$3; outf=$4; vars=$5; shift 5
D=$(cd "$(dirname "$0")" && pwd)
for seed in "$@"; do
  for v in ${vars//,/ }; do
    $D/ab_floor.sh $v $fad $no $pb $seed >> $outf 2>&1
  done
done
