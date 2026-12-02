#!/bin/bash
# The bench rows of docs/KNOWN-BITS-FLOOR-FINDINGS.md, one process at a time,
# in the order they ran (a container restart cut the first run after the
# STATUS row at No -14; the rest ran from there with the same seeds).
# KB: the tool (default utils/kb_bench of this tree); output on stdout.
cd "$(dirname "$0")"
KB=${KB:-../../../utils/kb_bench}
N=${N:-400}
types="accept call status poll req disconnect"
i=0
for x in -12.0 -12.5 -13.0; do
  for t in $types; do i=$((i+1)); $KB floor awgn $x $N $((5000 + i)) $t; done
done
for no in -16 -15 -14; do
  for t in $types; do i=$((i+1)); $KB floor ccir-poor $no $N $((6000 + i)) $t; done
done
for t in status poll req; do
  $KB floor awgn -12.5 $N 7101 $t wrongseed
  $KB floor ccir-poor -15 $N 7102 $t wrongseed
done
$KB floornoise 1000 7201
for t in accept poll; do $KB floor itur-mdv -15 $N 7301 $t; done
# CCIR Poor either side of the three levels above: stock's 25 % point lies
# above -9.9 dB, known bits' below -11.9.
for t in accept poll; do
  $KB floor ccir-poor -17 $N 6101 $t
  $KB floor ccir-poor -13 $N 6102 $t
done
