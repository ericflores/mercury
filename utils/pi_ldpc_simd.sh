#!/bin/bash
# pi_ldpc_simd.sh -- proposal 39 stage 2 on a Raspberry Pi: the NEON LDPC
# kernels (neon, neon3, neon4, neon4p, neon5) and the plain C ones (scalar2, scalar3)
# against the scalar flat decoder and the stock one (all bit-identical),
# same inputs, one core.  First the identity test (tests/test_ldpc_flat checks
# every kernel the CPU has, NEON included, against the stock decoder, and the
# phi0 table against phi0() over every input), then the timings, two runs.
# Runs in the background; result in ~/mercury-pi-simd.txt, ends with ALL DONE,
# and is then uploaded to the fork's bench-results branch as
# results/ldpc-pi-<machine>-<date>.txt (utils/bench_upload.sh; the upload's own
# messages go to ~/mercury-pi-simd.txt.log).
# From a PC, utils/pi_ldpc.sh does all of it over ssh (start, wait, copy back,
# upload with the PC's GitHub login): the Pi needs no login of its own.
set -u
OUT=$HOME/mercury-pi-simd.txt; DIR=$HOME/mercury-pi
if [ "${PI_SIMD_CHILD:-}" != 1 ]; then
  PI_SIMD_CHILD=1 nohup bash "$0" > "$OUT.log" 2>&1 &
  echo "Started. Result: $OUT (wait for ALL DONE)"; exit 0
fi
rm -f "$HOME/mercury-pi-simd.collected"
{
  date -u; uname -m; vcgencmd measure_temp 2>/dev/null; vcgencmd get_throttled 2>/dev/null
  rm -rf $DIR && git clone -q --depth 1 -b claude/mercury-adaptive-modem-o5hsi7 https://github.com/ericflores/mercury.git $DIR && git -C $DIR log --oneline -1
  cd $DIR || exit 1
  make -C modem/freedv libfreedvdata.a -j4 >/dev/null || { echo "BUILD FAILED"; echo "ALL DONE $(date -u)"; exit 1; }
  make -C tests test_ldpc_flat >/dev/null && echo "--- test_ldpc_flat (identity of every kernel, stock vs flat vs NEON)" \
    && ./tests/test_ldpc_flat; echo "test_ldpc_flat exit $?"
  make -C utils ldpc_speed >/dev/null && cd utils || exit 1
  # the kernels this CPU has: scalar, and neon on an aarch64 (or NEON armhf) build
  for i in 1 2; do ./ldpc_speed 2.5 1 all; done
  echo "--- what ldpc_flat_new() picks (simd) against flat and stock"
  ./ldpc_speed 2.5 1 stock,flat,simd
  vcgencmd measure_temp 2>/dev/null; vcgencmd get_throttled 2>/dev/null; vcgencmd measure_clock arm 2>/dev/null
  echo "ALL DONE $(date -u)"
} > "$OUT" 2>&1
# PI_SIMD_NO_UPLOAD=1: utils/pi_ldpc.sh on the PC collects and uploads instead
[ "${PI_SIMD_NO_UPLOAD:-}" = 1 ] || bash "$DIR/utils/bench_upload.sh" "$OUT" "ldpc-pi-$(uname -m)-$(date -u +%Y%m%d-%H%M).txt"
