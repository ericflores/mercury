#!/bin/bash
# The demapper variant (KB_DEMAP=1) at the points where it can matter.
cd "$(dirname "$0")"
KB=${KB:-../../../utils/kb_bench}
N=${N:-400}
export KB_DEMAP=1
for t in accept call poll disconnect; do
  $KB floor awgn -12.5 $N 8101 $t
  $KB floor ccir-poor -15 $N 8102 $t
done
