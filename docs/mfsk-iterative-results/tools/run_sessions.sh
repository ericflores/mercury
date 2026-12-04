#!/bin/bash
# Floor sessions with the loop on in one station only (a mixed peer): A
# sends PAYLOAD bytes to B over the sock transport, the Watterson channel,
# the forward path faded (CCIR Poor) at NO_FWD (the floor's cliff), the
# reverse clean.  Each station runs through a wrapper that sets
# MERCURY_MFSK_ITERATIVE for it alone.  Usage:
#   run_sessions.sh OUTDIR NO_FWD "SEEDS" [PAYLOAD]
# Writes OUTDIR/<on-station>_s<seed>/ (the stations' logs) and a summary.
set -e
R=$(cd "$(dirname "$0")/../../.." && pwd)
OUT=$1; NO=$2; SEEDS=$3; PAY=${4:-400}
mkdir -p "$OUT"
for w in on off; do
  printf '#!/bin/sh\nMERCURY_MFSK_ITERATIVE=%s exec %s "$@"\n' "$([ $w = on ] && echo 1 || echo 0)" "$R/mercury" > "$OUT/mercury_$w.sh"
  chmod +x "$OUT/mercury_$w.sh"
done
cd "$R/tests/integration"
for seed in $SEEDS; do
  for on in B A; do
    d="$OUT/on${on}_s$seed"; mkdir -p "$d"
    if [ $on = B ]; then a=off; b=on; else a=on; b=off; fi
    t0=$(date +%s)
    env -u MERCURY_MFSK_ITERATIVE -u MERCURY_RX_ALL \
      MERCURY_CH_ENGINE=watterson MERCURY_TEST_TRANSPORT=sock MERCURY_TEST_SEED=$seed \
      MERCURY_CH_FADING_FWD=ccir-poor MERCURY_CH_NO_FWD=$NO MERCURY_CH_NO_REV=-30 \
      MERCURY_TEST_PAYLOAD_B=$PAY MERCURY_TEST_PAYLOAD_RANDOM=1 MERCURY_TEST_VERBOSE=1 \
      MERCURY_TEST_LOGDIR="$d" MERCURY_TEST_BIN_A="$OUT/mercury_$a.sh" MERCURY_TEST_BIN_B="$OUT/mercury_$b.sh" \
      go test -count=1 -timeout 20m -run '^TestMercuryARQTransfer$' -v ./... > "$d/go.log" 2>&1 && st=ok || st=FAIL
    t1=$(date +%s)
    p7=$(cat "$d"/*.timing.log 2>/dev/null | grep -c "rx decode path 7" || true)
    mf=$(grep -h "Decoded frame" "$d"/B.stderr.log 2>/dev/null | awk '{print $9}' | sort | uniq -c | tr -s ' \n' ' ')
    echo "seed $seed, loop on in $on: $st, $((t1 - t0)) s, B decoded:$mf, path-7 lines (both stations) $p7" | tee -a "$OUT/summary.txt"
  done
done
