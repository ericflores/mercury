#!/bin/sh
# utils/scan_bench.sh -- a caller reaching a gateway whose host scans, swept
# over the host's settings: the stay on the channel, the length of the scan
# list, the SNR, and where in the scan cycle the call falls.
#
# Each trial is tests/integration's TestScanBench (see its comment): the real
# binary on both ends, audio paced in real time, so a trial lasts as long as
# the connect it measures (up to LIMIT seconds).  Trials run JOBS at a time;
# keep JOBS at or under half the cores, the decoders must keep up with real
# time.
#
#   utils/scan_bench.sh run <results.txt>       append one line per trial
#   utils/scan_bench.sh summary <results.txt>   one line per cell
#
# The grid, from the environment (defaults in brackets):
#   DWELLS    stays on the gateway's channel, seconds        [4 8 15]
#   CHANNELS  entries in the scan list, each stayed on alike [2 4]
#   SNRS      SNR in 3 kHz of the caller's first CALL, dB; "clean" for none [5 -9]
#   PHASES    trials per cell, spread evenly over the scan cycle [8]
#   LIMIT     seconds the caller may try                     [200]
#   HOP       1: the host sends LISTEN OFF / ON at each hop  [0]
#   CALLER_INI  the caller's ini text, \n for newlines       []
#   GW_ENV    environment for the gateway alone              []
#   RETRIES   RETRIES sent to the caller                     []
#   JOBS      trials at a time                               [2]
#
# A trial already in the results file (same cell and phase) is not run again,
# so an interrupted sweep continues where it stopped.
set -eu

cmd=${1:-}; out=${2:-}
[ -n "$cmd" ] && [ -n "$out" ] || { sed -n '2,29p' "$0"; exit 1; }
root=$(cd "$(dirname "$0")/.." && pwd)

summary() {
    # cell = everything but phase, seed and the outcome
    awk '
    /^SCANBENCH / {
        cell = ""; t = 0; c = 0
        for (i = 2; i <= NF; i++) {
            split($i, kv, "=")
            if (kv[1] == "t") t = kv[2] + 0
            else if (kv[1] == "connected") c = kv[2] + 0
            else if (kv[1] ~ /^(dwell|other|snr|hop|ini|gw_env|retries)$/) cell = cell " " $i
        }
        n[cell]++
        if (c) { k[cell]++; ts[cell, k[cell]] = t
                 if (t <= 30) a[cell]++; if (t <= 60) b[cell]++; if (t <= 120) d[cell]++ }
    }
    END {
        for (cell in n) {
            m = k[cell] + 0
            # insertion sort of the connect times
            for (i = 2; i <= m; i++) { v = ts[cell, i]
                for (j = i - 1; j >= 1 && ts[cell, j] > v; j--) ts[cell, j + 1] = ts[cell, j]
                ts[cell, j + 1] = v }
            med = m ? ts[cell, int((m + 1) / 2)] : -1
            printf "%s | n=%d connected=%d within30=%d within60=%d within120=%d median_t=%.1f max_t=%.1f\n",
                   cell, n[cell], m, a[cell] + 0, b[cell] + 0, d[cell] + 0, med, m ? ts[cell, m] : -1
        }
    }' "$1" | sort
}

if [ "$cmd" = summary ]; then summary "$out"; exit 0; fi
[ "$cmd" = run ] || { echo "run or summary" >&2; exit 1; }

DWELLS=${DWELLS:-"4 8 15"}; CHANNELS=${CHANNELS:-"2 4"}; SNRS=${SNRS:-"5 -9"}
PHASES=${PHASES:-8}; LIMIT=${LIMIT:-200}; HOP=${HOP:-0}; JOBS=${JOBS:-2}
CALLER_INI=${CALLER_INI:-}; GW_ENV=${GW_ENV:-}; RETRIES=${RETRIES:-}

[ -x "$root/mercury" ] || { echo "build mercury first (make)" >&2; exit 1; }
bin=$(mktemp -d)/scanbench.test
(cd "$root/tests/integration" && go test -c -o "$bin" .)
touch "$out"
out=$(cd "$(dirname "$out")" && pwd)/$(basename "$out")

list=$(mktemp)
for snr in $SNRS; do for dwell in $DWELLS; do for nch in $CHANNELS; do
    other=$(awk "BEGIN { print $dwell * ($nch - 1) }")
    i=0
    while [ $i -lt "$PHASES" ]; do
        phase=$(awk "BEGIN { printf \"%.1f\", ($i + 0.5) * $dwell * $nch / $PHASES }")
        snrkey=$snr; [ "$snr" = clean ] || snrkey=$(awk "BEGIN { printf \"%g\", $snr }")
        # the keys TestScanBench prints, to find a trial that was already run
        key="dwell=$dwell deaf=0.5 other=$other phase=$(awk "BEGIN { printf \"%g\", $phase }") hold=60 hop=$HOP snr=$snrkey "
        if ! grep -F -- "$key" "$out" | grep -F -- "ini=\"$CALLER_INI\" gw_env=\"$GW_ENV\"" | grep -qF -- "retries=$RETRIES "; then
            echo "$dwell $other $phase $snr $((i + 1))" >> "$list"
        fi
        i=$((i + 1))
    done
done; done; done
echo "$(wc -l < "$list") trials to run, $JOBS at a time, results in $out" >&2

export MERCURY_SCAN_BENCH=1 MERCURY_SCAN_OUT="$out" MERCURY_SCAN_LIMIT_S="$LIMIT" MERCURY_SCAN_HOP_CMDS="$HOP" \
       MERCURY_SCAN_CALLER_INI="$CALLER_INI" MERCURY_SCAN_GW_ENV="$GW_ENV" MERCURY_SCAN_RETRIES="$RETRIES" \
       MERCURY_BIN="$root/mercury" SCAN_BENCH_BIN="$bin"
cd "$root/tests/integration"
# shellcheck disable=SC2016
xargs -P "$JOBS" -L 1 sh -c '
    snr=$4; [ "$snr" = clean ] && snr=""
    MERCURY_SCAN_DWELL_S=$1 MERCURY_SCAN_OTHER_S=$2 MERCURY_SCAN_PHASE_S=$3 MERCURY_SCAN_SNR_DB=$snr \
    MERCURY_SCAN_SEED=$5 "$SCAN_BENCH_BIN" -test.run "^TestScanBench\$" -test.count=1 -test.timeout 20m \
        > /dev/null 2>&1 || echo "trial failed: $*" >&2' sh < "$list"
rm -f "$list"
summary "$out"
