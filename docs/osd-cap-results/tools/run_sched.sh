#!/bin/sh
# every schedule x variant x point, NCTRL sign-randomised controls per frame,
# three jobs at a time on the 4-core VM (one core left idle)
# usage: run_sched.sh NCTRL   (from the osdcap directory)
B=./tools/osdm_bench
N=${1:-4}
for p in ccir_n20 awgn_m12 awgn_m13 ccir_n18 ccir_n16 awgn_m14; do
  for v in none POLL37 ACCEPT81; do echo "$p $v"; done
done | xargs -P 3 -L 1 sh -c "$B sched raw/\$0.frm raw/masks.txt \$1 $N > raw/sched_\$0_\$1.tsv"
