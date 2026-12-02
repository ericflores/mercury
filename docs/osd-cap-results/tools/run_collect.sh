#!/bin/sh
# collect every capture at the previous run's points, seeds and trial counts
# usage: run_collect.sh (from the osdcap directory)
B=./tools/osdm_bench
printf '%s\n' \
 "awgn -13 5000 102 awgn_m13" \
 "awgn -14 4500 104 awgn_m14" \
 "ccir-poor -16 3600 203 ccir_n16" \
 "ccir-poor -20 3300 201 ccir_n20" \
 "awgn -12 2700 101 awgn_m12a" \
 "ccir-poor -18 2400 202 ccir_n18" |
xargs -P 3 -L 1 sh -c "$B collect2 \$0 \$1 \$2 \$3 raw/\$4.frm > raw/\$4.collect.txt"
