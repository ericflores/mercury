#!/bin/bash
# pi_job.sh -- run a measurement script on a board over ssh from this PC,
# wait for it, and upload its report to the fork's bench-results branch, so
# the report never has to be copied by hand.
#
#   curl -sL https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils/pi_job.sh -o pi_job.sh && bash pi_job.sh JOB [USER@PI_ADDRESS]
#
# JOB is the name of a script in utils/ of the development branch (without
# .sh), for example pi_ldpc_one_decoder. The board fetches that script and
# runs it under nohup with REPORT set to the file it must write. The address
# is remembered in ~/.mercury-pi-host after the first call. ssh must work
# without a password (BatchMode).
#
# If the connection drops, run the same command again: it waits for a running
# job, or collects a finished one that was never uploaded. The report is
# uploaded as results/JOB-ARCH-YYYYMMDD-HHMM.txt (-FAILED if the job failed),
# with home directory paths replaced by ~. The board's name is never sent.
# PI_JOB_POLL: seconds between progress checks (default 60).
# PI_JOB_NO_REMEMBER=1: do not store the address in ~/.mercury-pi-host (used by
# bench_queue.sh when it names the board itself).  The board may be a Mac:
# the runner only uses sh, curl, env, tail and sed.
# PI_JOB_ARGS: environment assignments passed to the job, e.g. "FULL=1".
set -u
JOB=${1:-}; [ -n "$JOB" ] || { echo "usage: bash pi_job.sh JOB [USER@PI_ADDRESS]"; exit 2; }
case $JOB in *[!a-zA-Z0-9_]*) echo "JOB must be a plain script name"; exit 2;; esac
RAW=${PI_JOB_RAW:-https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils}   # PI_JOB_RAW, PI_JOB_UPLOAD: for testing
HOSTFILE=$HOME/.mercury-pi-host
PI=${2:-$(cat "$HOSTFILE" 2>/dev/null)}
[ -n "$PI" ] || { echo "usage: bash pi_job.sh $JOB USER@PI_ADDRESS"; exit 2; }
POLL=${PI_JOB_POLL:-60}
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=15 -o ServerAliveInterval=30)
SCP=(scp -q -o BatchMode=yes -o ConnectTimeout=15)
"${SSH[@]}" "$PI" true || { echo "cannot ssh to $PI without a password"; exit 1; }
[ -n "${PI_JOB_NO_REMEMBER:-}" ] || echo "$PI" > "$HOSTFILE"
W=$(mktemp -d); trap 'rm -rf "${W:?}"' EXIT
P=mercury-job-$JOB            # file prefix in the board's home directory

running()   { "${SSH[@]}" "$PI" "test -f $P.pid && kill -0 \$(cat $P.pid) 2>/dev/null"; }
finished()  { "${SSH[@]}" "$PI" "grep -q '^ALL DONE exit=' $P.txt 2>/dev/null"; }
collected() { "${SSH[@]}" "$PI" "test -f $P.collected"; }

start() {
  cat > "$W/runner.sh" <<RUNNER
cd "\$HOME"
rm -f $P.txt $P.collected
STATUS=0
if curl -fsSL "$RAW/$JOB.sh" -o $P.sh; then
  env ${PI_JOB_ARGS:-} REPORT="\$HOME/$P.txt" bash $P.sh > $P.console.log 2>&1 || STATUS=\$?
else
  echo "cannot download $JOB.sh" > $P.txt; STATUS=1
fi
if [ "\$STATUS" -ne 0 ]; then { echo "--- console (last 40 lines)"; tail -n 40 $P.console.log; } >> $P.txt; fi
sed "s|\$HOME|~|g; s|/home/[^/[:space:]]*|~|g; s|/Users/[^/[:space:]]*|~|g" $P.txt > $P.txt.tmp && mv -f $P.txt.tmp $P.txt
echo "ALL DONE exit=\$STATUS \$(date -u)" >> $P.txt
RUNNER
  "${SCP[@]}" "$W/runner.sh" "$PI:$P.runner.sh" || return 1
  "${SSH[@]}" "$PI" "nohup bash $P.runner.sh > $P.log 2>&1 < /dev/null & echo \$! > $P.pid" || return 1
  echo "Started $JOB on the board. Progress every ${POLL}s:"
}

wait_done() {
  local last="" st
  while :; do
    st=$("${SSH[@]}" "$PI" "
      a=\$(grep -c '^ALL DONE exit=' $P.txt 2>/dev/null); l=\$(tail -n 1 $P.txt 2>/dev/null | cut -c1-90)
      if test -f $P.pid && kill -0 \$(cat $P.pid) 2>/dev/null; then r=1; else r=0; fi
      echo \"done \${a:-0} running \$r | \$l\"" 2>/dev/null) || { echo "$(date +%T) no answer, retrying"; sleep "$POLL"; continue; }
    [ "$st" = "$last" ] || { echo "$(date +%T) $st"; last=$st; }
    case "$st" in
      "done 1"*) return 0 ;;
      *"running 0"*) echo "The job stopped without finishing:"; "${SSH[@]}" "$PI" "tail -n 20 $P.log $P.console.log 2>/dev/null"; return 1 ;;
    esac
    sleep "$POLL"
  done
}

collect() {
  local out arch status name
  out=$W/report.txt
  "${SCP[@]}" "$PI:$P.txt" "$out" || return 1
  arch=$("${SSH[@]}" "$PI" "uname -m" | tr -cd 'a-zA-Z0-9_'); arch=${arch:-unknown}
  status=$(sed -n 's/^ALL DONE exit=\([0-9]*\) .*/\1/p' "$out" | tail -n 1); STATUS=${status:-1}
  name=$JOB-$arch-$(date -u +%Y%m%d-%H%M).txt
  [ "$STATUS" -eq 0 ] || name=${name%.txt}-FAILED.txt
  cp "$out" "$name" || return 1
  if [ -n "${PI_JOB_UPLOAD:-}" ]; then cp "$PI_JOB_UPLOAD" "$W/up.sh"; else curl -fsSL "$RAW/bench_upload.sh" -o "$W/up.sh"; fi || return 1
  bash "$W/up.sh" "$name" "$name" || return 1
  "${SSH[@]}" "$PI" "touch $P.collected"
  echo "Local copy: $name"
  tail -n 3 "$name"
}

STATUS=0
if finished && ! collected; then
  echo "A finished $JOB run was never uploaded: uploading it."
  collect || exit 1
elif ! finished && running; then
  echo "$JOB is already running on the board: waiting for it."
  wait_done && collect || exit 1
else
  start && wait_done && collect || exit 1
fi
echo "Done. Tell the session: $JOB is uploaded."
exit "$STATUS"
