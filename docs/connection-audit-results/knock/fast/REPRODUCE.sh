#!/bin/sh
# The fast knock's bench (utils/fknock_bench.c): every run behind TABLES.md.
#
#   sh docs/connection-audit-results/knock/fast/REPRODUCE.sh STAGE [OUTDIR]
#
# from the repository's root.  STAGE is one of the names below, or "all".
# Outputs go to OUTDIR (default: this directory's raw/).  Runs are seeded:
# seed 1 is calibration (the thresholds were chosen on it), seed 2 is every
# table.  Two processes at a time at most; times are for one x86 core.
#
# raw/dmin11/ holds stages A, D and E run again with FKNOCK_DMIN=11 in the
# environment (the caller's rule: only knock words at least 11 errors from
# DATAC16's unique word on its 22 bits):
#   FKNOCK_DMIN=11 sh .../REPRODUCE.sh A docs/connection-audit-results/knock/fast/raw/dmin11
set -e
HERE=$(dirname "$0")
OUT=${2:-$HERE/raw}
B=utils/fknock_bench
mkdir -p "$OUT/calib"

# Calibration grid: only to have counts on screen; the choice is made from
# the histograms with utils/fknock_roc.py.
CAL="c:0.60:-1:-1;c:0.64:0.36:-1;c:0.66:0.40:-1;c:0.70:0.44:-1;n:0.80:-1:-1;n:0.84:0.60:-1"
# The rules of the tables, chosen on the calibration run: [0] loose, [3]
# strict, [5] rho alone (what the per-half test is for), [6] the noncoherent
# decoder's loose rule; [1] [2] [4] [7] the same with the unique-word veto
# (a lock whose hard decisions are within 4 or 5 errors of DATAC16's unique
# word is a control frame, not a knock: added after the first C2 run).
RULES=${RULES:-"c:0.63:0.52:-1;c:0.63:0.52:-1:4;c:0.63:0.52:-1:5;c:0.68:0.56:-1;c:0.68:0.56:-1:5;c:0.64:-1:-1;n:0.79:0.76:-1;n:0.79:0.76:-1:5"}

build() {
  make -C modem/freedv libfreedvdata.a -j2
  make -C utils fknock_bench
}

selfcheck() {              # about 6 min
  $B sc1 1000 > "$OUT/sc1.txt"
  $B sc2 > "$OUT/sc2.txt"
  $B sc3 400 0 > "$OUT/sc3.txt"
  $B fadecheck > "$OUT/fadecheck.txt"
}

calib() {                  # seed 1
  $B noise 1 6 0.0 64 "$CAL" "$OUT/calib/noise_forced.csv" > "$OUT/calib/noise_forced.txt"
  $B awgn 1 400 -14 -2 1 0 dir "$CAL" "$OUT/calib/knock_dir.csv" > "$OUT/calib/knock_dir.txt"
  $B awgn 1 400 -14 -2 1 0 cq "$CAL" "$OUT/calib/knock_cq.csv" > "$OUT/calib/knock_cq.txt"
  for s in 10 -6; do
    $B foreign 1 20000 $s 64 "$CAL" "$OUT/calib/foreign_$s.csv" > "$OUT/calib/foreign_$s.txt"
    $B other 1 20000 $s rand 64 "$CAL" "$OUT/calib/other_rand_$s.csv" > "$OUT/calib/other_rand_$s.txt"
  done
  $B other 1 20000 0 rand 64 "$CAL" "$OUT/calib/other_rand_0.csv" > "$OUT/calib/other_rand_0.txt"
  python3 utils/fknock_roc.py "$OUT/calib" > "$OUT/calib/roc.txt"
}

A() {                      # seed 2; about 12 min
  for k in dir cq; do
    $B awgn 2 500 -14 -2 1 0,25,50,-50 $k "$RULES" "$OUT/A_$k.csv" > "$OUT/A_$k.txt"
  done
}

C1() { $B noise 2 24 -1 64 "$RULES" "$OUT/C1_noise.csv" > "$OUT/C1_noise.txt"; }   # 24 h of audio, about 20 min

C2() {                     # about 40 min
  for s in 10 -6; do
    $B foreign 2 100000 $s 64 "$RULES" "$OUT/C2_foreign_$s.csv" > "$OUT/C2_foreign_$s.txt"
  done
  $B foreign 2 50000 -9 64 "$RULES" "$OUT/C2_foreign_-9.csv" > "$OUT/C2_foreign_-9.txt"
}

C3() {
  for s in 10 0 -6 -9; do
    $B other 2 20000 $s rand 64 "$RULES" "$OUT/C3_other_rand_$s.csv" > "$OUT/C3_other_rand_$s.txt"
    $B other 2 20000 $s bit 15 "$RULES" "$OUT/C3_other_bit_$s.csv" > "$OUT/C3_other_bit_$s.txt"
  done
}

C4() {
  $B signals 2 300 10 64 "$RULES" > "$OUT/C4_signals_10.txt"
  $B signals 2 300 -6 64 "$RULES" > "$OUT/C4_signals_-6.txt"
}

D() {                      # about 8 min
  for c in flat1.0 flat0.1 ccir-poor ccir-good; do
    $B fade 2 $c 300 -9,-6,-3,0,3,6 "$RULES" > "$OUT/D_$c.txt"
  done
}

E() {
  for s in 5 -6; do
    $B legacy1 2 5000 $s > "$OUT/E1_legacy_$s.txt"
    $B legacy3 2 200 $s 0.3,0.5,1.0,1.5 > "$OUT/E3_after_knock_$s.txt"
  done
  $B trace 2 5 knock > "$OUT/E1_trace_knock_5.txt"
}

F() { $B awgn 2 500 -10 20 2 0 dir "$RULES" > "$OUT/F_snr_estimate.txt"; }

G() {
  $B awgn 2 500 -14 -2 1 0,25 ack "$RULES" "$OUT/G_ack.csv" > "$OUT/G_ack.txt"
  $B blind 2 1000 -14 -2 1 > "$OUT/G_blind3.txt"
}

case "${1:-}" in
  build | selfcheck | calib | A | C1 | C2 | C3 | C4 | D | E | F | G) "$1" ;;
  all) build; selfcheck; calib; A; C1; C2; C3; C4; D; E; F; G ;;
  *) echo "usage: $0 build|selfcheck|calib|A|C1|C2|C3|C4|D|E|F|G|all [outdir]" >&2; exit 1 ;;
esac
