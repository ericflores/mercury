#!/bin/bash
# pi_ldpc.sh -- run from the PC: the LDPC kernels checked and timed on the
# Raspberry Pi over ssh (key login, no password), the result copied back to
# the PC and uploaded to the fork's bench-results branch.  The Pi needs no
# GitHub login.  It drives utils/pi_ldpc_simd.sh the way pi_chain.sh drives
# the chain bench.
#
#   curl -sL https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils/pi_ldpc.sh -o pi_ldpc.sh && bash pi_ldpc.sh
#
# The Pi's address is the one pi_chain.sh remembered in ~/.mercury-pi-host;
# the first time, give it: bash pi_ldpc.sh USER@PI_ADDRESS.
#
# What one call does, in this order:
#   - a finished run that was never collected (one started by hand on the Pi,
#     say): collects and uploads it; if it measured an older commit than the
#     branch has now, a new run follows;
#   - a run going on the Pi: waits for it, collects it, uploads it;
#   - otherwise starts a run, waits, collects, uploads.
# The run is under nohup on the Pi: if the PC sleeps or the connection drops,
# run this again and it picks the same run up.
set -u
BRANCH=claude/mercury-adaptive-modem-o5hsi7
REPO=https://github.com/ericflores/mercury.git
RAW=https://raw.githubusercontent.com/ericflores/mercury/$BRANCH/utils
HOSTFILE=$HOME/.mercury-pi-host
PI=${1:-$(cat "$HOSTFILE" 2>/dev/null)}
[ -n "$PI" ] || { echo "usage: bash pi_ldpc.sh USER@PI_ADDRESS"; exit 2; }
POLL=${PI_LDPC_POLL:-60}                      # PI_LDPC_POLL, PI_LDPC_RUN: for testing
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=15 -o ServerAliveInterval=30)
"${SSH[@]}" "$PI" true || { echo "cannot ssh to $PI without a password"; exit 1; }
echo "$PI" > "$HOSTFILE"
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
if [ -n "${PI_LDPC_RUN:-}" ]; then cp "$PI_LDPC_RUN" "$W/run.sh"; else curl -fsSL "$RAW/pi_ldpc_simd.sh" -o "$W/run.sh"; fi \
  && curl -fsSL "$RAW/bench_upload.sh" -o "$W/up.sh" || { echo "download failed"; exit 1; }
HEAD=$(git ls-remote "$REPO" "refs/heads/$BRANCH" 2>/dev/null | cut -f1)

running()  { "${SSH[@]}" "$PI" 'test -f mercury-pi-simd.pid && kill -0 $(cat mercury-pi-simd.pid) 2>/dev/null || pgrep -f "[l]dpc_speed|[t]est_ldpc_flat|[p]i_ldpc_simd" >/dev/null'; }
finished() { "${SSH[@]}" "$PI" 'grep -q "^ALL DONE" mercury-pi-simd.txt 2>/dev/null'; }
collected(){ "${SSH[@]}" "$PI" 'test -f mercury-pi-simd.collected'; }

start() {
  scp -q -o BatchMode=yes "$W/run.sh" "$PI:mercury-pi-simd-run.sh" || exit 1
  "${SSH[@]}" "$PI" 'rm -f mercury-pi-simd.txt mercury-pi-simd.collected; PI_SIMD_CHILD=1 PI_SIMD_NO_UPLOAD=1 nohup bash mercury-pi-simd-run.sh > mercury-pi-simd.txt.log 2>&1 < /dev/null & echo $! > mercury-pi-simd.pid' || exit 1
  echo "Started on $PI. A Pi 3 takes an hour or more; progress below."
}

wait_done() {
  local last="" st
  while :; do
    st=$("${SSH[@]}" "$PI" 'l=$(tail -n 1 mercury-pi-simd.txt 2>/dev/null | cut -c1-60); a=$(grep -c "^ALL DONE" mercury-pi-simd.txt 2>/dev/null); t=$(vcgencmd measure_temp 2>/dev/null); echo "done ${a:-0} $t | $l"' 2>/dev/null) \
      || { echo "$(date +%T) no answer from the Pi, retrying"; sleep "$POLL"; continue; }
    [ "$st" != "$last" ] && echo "$(date +%T) $st"; last=$st
    case "$st" in "done 1"*) return 0 ;; esac
    if ! running && ! finished; then echo "The run on $PI stopped without finishing. Its log:"; "${SSH[@]}" "$PI" 'tail -n 20 mercury-pi-simd.txt mercury-pi-simd.txt.log 2>/dev/null'; exit 1; fi
    sleep "$POLL"
  done
}

# sets STALE=1 when the collected result measured another commit than HEAD
collect() {
  local name out mach c
  out=$(mktemp "$W/res.XXXXXX")
  scp -q -o BatchMode=yes "$PI:mercury-pi-simd.txt" "$out" || exit 1
  mach=$(sed -n 2p "$out" | tr -cd 'a-zA-Z0-9_'); name=ldpc-pi-${mach:-unknown}-$(date -u +%Y%m%d-%H%M).txt
  cp "$out" "$HOME/mercury-$name"
  STALE=1
  for c in $(sed -n 1,8p "$out" | grep -oE '^[0-9a-f]{7,40} ' | tr -d ' '); do
    case "$HEAD" in "$c"*) STALE=0 ;; esac
  done
  [ -n "$HEAD" ] || STALE=0
  grep -E 'Tests|exit|BUILD FAILED|ALL DONE' "$out" | tail -4
  echo "Copied to $HOME/mercury-$name"
  if bash "$W/up.sh" "$HOME/mercury-$name" "$name"; then "${SSH[@]}" "$PI" 'touch mercury-pi-simd.collected'; else exit 1; fi
}

STALE=0
# "finished" is asked first: the run's process may outlive its ALL DONE line
if finished && ! collected; then
  echo "A finished run on $PI was never collected: collecting it."
  collect
  if [ "$STALE" = 1 ]; then
    echo "That run measured an older commit than the branch has now: starting a new one."
    sleep 61   # so that the two uploads cannot take the same name
    start; wait_done; collect
  fi
elif ! finished && running; then
  echo "A run is already going on $PI: waiting for it."
  wait_done; collect
else
  start; wait_done; collect
fi
