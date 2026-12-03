#!/bin/bash
# pi_chain.sh -- run from the PC: the decode chain measured on the Raspberry
# Pi over ssh (key login, no password), the result copied back to the PC and
# uploaded to the fork's bench-results branch.
#
#   curl -sL https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils/pi_chain.sh -o pi_chain.sh && bash pi_chain.sh USER@PI_ADDRESS
#
# The Pi address is remembered in ~/.mercury-pi-host, so later runs need only
# "bash pi_chain.sh".  The test runs on the Pi under nohup: if the PC sleeps
# or the connection drops, it keeps going; run "bash pi_chain.sh" again and it
# waits for the same run instead of starting another, then collects it.
# Optional second and third arguments: N bursts a row (default 150) and
# parallel rows (default 2, to stay below the Pi's soft temperature limit).
set -u
RAW=https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils
HOSTFILE=$HOME/.mercury-pi-host
PI=${1:-$(cat "$HOSTFILE" 2>/dev/null)}
[ -n "$PI" ] || { echo "usage: bash pi_chain.sh USER@PI_ADDRESS"; exit 2; }
N=${2:-150}; J=${3:-2}
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=15 -o ServerAliveInterval=30)
"${SSH[@]}" "$PI" true || { echo "cannot ssh to $PI without a password"; exit 1; }
echo "$PI" > "$HOSTFILE"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
curl -fsSL "$RAW/chain_bench_run.sh" -o "$W/run.sh" && curl -fsSL "$RAW/bench_upload.sh" -o "$W/up.sh" || { echo "download failed"; exit 1; }

# a run already going on the Pi? then wait for it, do not start another
if "${SSH[@]}" "$PI" 'test -f mercury-chain.pid && kill -0 $(cat mercury-chain.pid) 2>/dev/null'; then
  echo "A run is already going on $PI: waiting for it."
elif "${SSH[@]}" "$PI" 'grep -q "^ALL DONE" mercury-chain.txt 2>/dev/null && ! test -f mercury-chain.collected'; then
  echo "A finished run on $PI was never collected: collecting it."
else
  scp -q -o BatchMode=yes "$W/run.sh" "$PI:mercury-chain-run.sh" || exit 1
  "${SSH[@]}" "$PI" "rm -f mercury-chain.txt mercury-chain.collected; nohup bash mercury-chain-run.sh \$HOME/mercury-chain.txt $N $J > mercury-chain.log 2>&1 < /dev/null & echo \$! > mercury-chain.pid" || exit 1
  echo "Started on $PI (N=$N, $J rows at a time). This takes a while; progress below."
fi
last=""
while :; do
  sleep 60
  st=$("${SSH[@]}" "$PI" 'n=$(grep -c "^chain " mercury-chain.txt 2>/dev/null); a=$(grep -c "^ALL DONE" mercury-chain.txt 2>/dev/null); t=$(vcgencmd measure_temp 2>/dev/null); echo "rows ${n:-0}/24 done ${a:-0} $t"' 2>/dev/null) || { echo "$(date +%T) no answer from the Pi, retrying"; continue; }
  [ "$st" != "$last" ] && echo "$(date +%T) $st"; last=$st
  case "$st" in *"done 1"*) break ;; esac
done
NAME=chain-pi-$(date -u +%Y%m%d-%H%M).txt
OUT=$HOME/mercury-$NAME
scp -q -o BatchMode=yes "$PI:mercury-chain.txt" "$OUT" || exit 1
"${SSH[@]}" "$PI" 'touch mercury-chain.collected'
tail -3 "$OUT"
bash "$W/up.sh" "$OUT" "$NAME"
