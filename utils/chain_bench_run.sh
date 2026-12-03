#!/bin/bash
# chain_bench_run.sh OUT [N] [JOBS] [POINTS] -- the decode chain (known bits,
# capped sum-product on the fast SIMD decoder, OSD, CRC) measured on the
# machine it runs on.  Called by amd_chain.sh (locally) and pi_chain.sh (on
# the Pi over ssh); it can also be run by hand.  Writes OUT, ending with
# ALL DONE.  Needs git, make and gcc.
#
#  1. clones the fork's development branch, builds the modem library and the
#     tools;
#  2. the identity tests: test_ldpc_flat (every SIMD kernel against the stock
#     decoder), test_ldpc_flat_bp (the decoder in instalments), test_ldpc_osd_simd
#     (every OSD path against the scalar one), test_decode_chain;
#  3. ldpc_speed stock,flat,simd: what the start-up timing selection picks here;
#     osd_speed: the OSD stage, scalar against NEON / AVX2 / AVX-512;
#  4. utils/kb_bench chain on the six DATAC16 control frame types at the cliff
#     points of docs/OSD-CHAIN-FINDINGS.md, N bursts a row, JOBS rows at a
#     time.  Each row prints frames delivered and the CPU per failed packet:
#     mean, then min / median / p95 / max (thread CPU time, so rows run in
#     parallel do not count each other's time).
#
# POINTS: a space-separated subset of "awgn12 awgn13 ccir18 ccir16".
set -u
OUT=$1; N=${2:-500}; JOBS=${3:-2}; POINTS=${4:-awgn12 awgn13 ccir18 ccir16}
DIR=$HOME/mercury-chain
BRANCH=claude/mercury-adaptive-modem-o5hsi7
{
  echo "# chain_bench_run N=$N JOBS=$JOBS POINTS=$POINTS"
  date -u; uname -a
  if command -v lscpu >/dev/null; then lscpu | grep -i -E "model name|^cpu\(s\)|max mhz"; fi
  grep -o -w -E "sse2|avx2|avx512f|avx512_vpopcntdq|asimd|neon" /proc/cpuinfo | sort -u | tr '\n' ' '; echo
  command -v vcgencmd >/dev/null && { vcgencmd measure_temp; vcgencmd get_throttled; vcgencmd measure_clock arm; }
  rm -rf "$DIR" && git clone -q --depth 1 -b $BRANCH https://github.com/ericflores/mercury.git "$DIR" || { echo "CLONE FAILED"; echo "ALL DONE"; exit 1; }
  git -C "$DIR" log --oneline -1
  cd "$DIR" || exit 1
  NJ=$(nproc)
  if ! make -C modem/freedv libfreedvdata.a -j"$NJ" >/dev/null || ! make -C utils kb_bench ldpc_speed osd_speed -j"$NJ" >/dev/null \
     || ! make -C tests test_ldpc_flat test_ldpc_flat_bp test_ldpc_osd_simd test_decode_chain -j"$NJ" >/dev/null; then
    echo "BUILD FAILED"; echo "ALL DONE $(date -u)"; exit 1
  fi
  for t in test_ldpc_flat test_ldpc_flat_bp test_ldpc_osd_simd test_decode_chain; do
    (cd tests && ./$t > /tmp/$t.$$ 2>&1); rc=$?
    echo "--- $t exit $rc: $(tail -2 /tmp/$t.$$ | tr '\n' ' ')"; rm -f /tmp/$t.$$
  done
  echo "--- ldpc_speed: stock, scalar flat, and the kernel the start-up timing picks (simd)"
  (cd utils && ./ldpc_speed 2.5 1 stock,flat,simd)
  echo "--- osd_speed: the OSD stage, scalar against the SIMD path this CPU has"
  for c in H_256_768_22 H_256_512_4 H_128_256_5; do utils/osd_speed $c 200; done
  echo "--- kb_bench chain, N=$N bursts a row"
  T0=$(date +%s)
  for p in $POINTS; do
    case $p in
      awgn12) a="awgn -12 1012" ;; awgn13) a="awgn -13 1013" ;;
      ccir18) a="ccir-poor -18 2018" ;; ccir16) a="ccir-poor -16 2016" ;; *) continue ;;
    esac
    for t in accept status disconnect poll req call; do
      set -- $a; echo "$1 $2 $3 $t"
    done
  done | xargs -P "$JOBS" -L 1 bash -c 'utils/kb_bench chain $1 $2 '"$N"' $3 $4 > /tmp/kbc.$$.$1.$2.$4 2>&1; cat /tmp/kbc.$$.$1.$2.$4; rm -f /tmp/kbc.$$.$1.$2.$4' _
  echo "--- kb_bench wall time $(( $(date +%s) - T0 )) s"
  command -v vcgencmd >/dev/null && { vcgencmd measure_temp; vcgencmd get_throttled; vcgencmd measure_clock arm; }
  echo "ALL DONE $(date -u)"
} > "$OUT" 2>&1
