#!/bin/bash
# pi_acq_fold.sh -- run utils/acq_fold_measure.sh on a Pi over ssh,
# collect the report on this PC and upload it to bench-results.  The Pi
# needs no push credentials or interaction while the measurement is running.
#
#   curl -sL https://raw.githubusercontent.com/ericflores/mercury/claude/ofdm-acquisition-cpu/utils/pi_acq_fold.sh -o pi_acq_fold.sh && bash pi_acq_fold.sh [USER@PI_ADDRESS]
#
# What one call does, in this order:
#   - collects/uploads a finished, uncollected run, repeating it if stale;
#   - waits for an active run and collects it;
#   - otherwise checks build packages, starts a nohup run, waits and collects.
# After a dropped connection, run the same command again to resume.
#
# Every ACQ_FOLD_* variable in this PC's environment is passed to the
# measurement on the remote host. See utils/acq_fold_measure.sh for the
# variable names.
# Example: ACQ_FOLD_IDLE_S=300 bash pi_acq_fold.sh
# PI_ACQ_FOLD_BRANCH and PI_ACQ_FOLD_REPO choose what is cloned there.
# PI_ACQ_FOLD_POLL sets seconds between progress checks (default 60).
# PI_ACQ_FOLD_UPLOAD names a local uploader script to use instead of the
# one fetched from the repository.
set -u
BRANCH=${PI_ACQ_FOLD_BRANCH:-claude/ofdm-acquisition-cpu}
REPO=${PI_ACQ_FOLD_REPO:-https://github.com/ericflores/mercury.git}
RAW=https://raw.githubusercontent.com/ericflores/mercury/claude/ofdm-acquisition-cpu/utils
HOSTFILE=$HOME/.mercury-pi-host
PI=${1:-$(cat "$HOSTFILE" 2>/dev/null)}
[ -n "$PI" ] || { echo "usage: bash pi_acq_fold.sh [USER@PI_ADDRESS]"; exit 2; }
POLL=${PI_ACQ_FOLD_POLL:-60}
SSH=(ssh -o BatchMode=yes -o ConnectTimeout=15 -o ServerAliveInterval=30)
SCP=(scp -q -o BatchMode=yes -o ConnectTimeout=15)
"${SSH[@]}" "$PI" true || { echo "cannot ssh to $PI without a password"; exit 1; }
echo "$PI" > "$HOSTFILE"
W=$(mktemp -d); trap 'rm -rf "${W:?}"' EXIT

# Install only missing packages, and never let sudo prompt for a password.
deps() {
  local missing
  missing=$("${SSH[@]}" "$PI" bash -s <<'DEPS'
for p in build-essential pkg-config libasound2-dev libpulse-dev libhamlib-dev make git; do
  dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep -q 'install ok installed' || echo "$p"
done
DEPS
) || { echo "Cannot check build dependencies on $PI"; return 1; }
  missing=${missing//$'\n'/ }
  [ -n "$missing" ] || { echo "Build dependencies already installed."; return 0; }
  echo "Missing on $PI: $missing"
  if ! "${SSH[@]}" "$PI" "sudo -n apt-get update && sudo -n apt-get install -y $missing"; then
    echo "Run this on $PI, then try again:"
    echo "sudo apt-get update && sudo apt-get install -y $missing"
    return 1
  fi
  echo "Installed on $PI: $missing"
}

running()  { "${SSH[@]}" "$PI" '{ test -f mercury-acq-fold.pid && kill -0 $(cat mercury-acq-fold.pid) 2>/dev/null; } || pgrep -f "[a]cq_fold_measure|[m]ercury-acq-fold-runner" >/dev/null'; }
finished() { "${SSH[@]}" "$PI" 'grep -q "^ALL DONE exit=" mercury-acq-fold.txt 2>/dev/null'; }
collected(){ "${SSH[@]}" "$PI" 'test -f mercury-acq-fold.collected'; }

start() {
  local acq_name
  deps || return 1
  {
    printf 'BRANCH=%q\nREPO=%q\n' "$BRANCH" "$REPO"
    while IFS= read -r acq_name; do
      printf 'export %s=%q\n' "$acq_name" "${!acq_name}"
    done < <(compgen -e ACQ_FOLD_)
    cat <<'RUNNER'
DIR=$HOME/mercury-acq-fold-src
RESULT=$HOME/mercury-acq-fold.txt; MEASURE=$HOME/mercury-acq-fold.measure; CONSOLE=$HOME/mercury-acq-fold.console.log
BUILD_LOG=${MEASURE}.build.log
rm -f "$RESULT" "$HOME/mercury-acq-fold.collected" "$MEASURE" "$BUILD_LOG"
STATUS=0; : > "$CONSOLE"
rm -rf "${DIR:?}"
git clone -q --depth 1 -b "$BRANCH" "$REPO" "$DIR" >"$CONSOLE" 2>&1 || STATUS=$?
sensors() {
  if command -v vcgencmd >/dev/null 2>&1; then
    vcgencmd measure_temp; vcgencmd get_throttled; vcgencmd measure_clock arm
  fi
  free -m
}
{
  date -u; uname -srm
  [ "$STATUS" -ne 0 ] || git -C "$DIR" rev-parse HEAD | sed 's/^/commit /'
  sensors
} > "$RESULT"
if [ "$STATUS" -eq 0 ]; then
  (cd "$DIR" && bash utils/acq_fold_measure.sh "$MEASURE") >>"$CONSOLE" 2>&1
  STATUS=$?
  [ ! -f "$MEASURE" ] || cat "$MEASURE" >> "$RESULT"
fi
{ echo "== after"; date -u; sensors; } >> "$RESULT"
# A failed measurement keeps useful diagnostics in its console and build logs.
if [ "$STATUS" -ne 0 ]; then
  {
    if [ -f "$CONSOLE" ]; then
      echo "--- measurement console (last 40 lines)"; tail -n 40 "$CONSOLE"
    fi
    if [ -f "$BUILD_LOG" ]; then
      echo "--- $BUILD_LOG (last 30 lines)"; tail -n 30 "$BUILD_LOG"
    fi
  } >> "$RESULT"
fi
FILTERED=$RESULT.filtered
tilde='~'
while IFS= read -r line || [ -n "$line" ]; do
  if [[ -n ${HOME:-} && ${HOME:-} != / ]]; then
    line=${line//"$HOME"/$tilde}
  fi
  printf '%s\n' "$line"
done < "$RESULT" | sed 's|/home/[^/[:space:]]*|~|g' > "$FILTERED"
FILTER_STATUSES=("${PIPESTATUS[@]}")
# Keep the original result if filtering or renaming fails.
if [ "${FILTER_STATUSES[0]}" -eq 0 ] && [ "${FILTER_STATUSES[1]}" -eq 0 ]; then
  mv -f "$FILTERED" "$RESULT" || :
fi
printf 'ALL DONE exit=%s %s\n' "$STATUS" "$(date -u)" >> "$RESULT"
exit "$STATUS"
RUNNER
  } > "$W/runner.sh"
  "${SCP[@]}" "$W/runner.sh" "$PI:mercury-acq-fold-runner.sh" || return 1
  "${SSH[@]}" "$PI" 'rm -f mercury-acq-fold.txt mercury-acq-fold.collected mercury-acq-fold.measure mercury-acq-fold.measure.build.log; nohup bash mercury-acq-fold-runner.sh > mercury-acq-fold.log 2>&1 < /dev/null & echo $! > mercury-acq-fold.pid' || return 1
  echo "Started on $PI. Progress below."
}

# Poll status and liveness together so a failed ssh can simply be retried.
wait_done() {
  local last="" st
  while :; do
    st=$("${SSH[@]}" "$PI" '
      l=$(tail -n 1 mercury-acq-fold.measure 2>/dev/null | cut -c1-100); a=$(grep -c "^ALL DONE exit=" mercury-acq-fold.txt 2>/dev/null); t=$(vcgencmd measure_temp 2>/dev/null)
      if { test -f mercury-acq-fold.pid && kill -0 $(cat mercury-acq-fold.pid) 2>/dev/null; } || pgrep -f "[a]cq_fold_measure|[m]ercury-acq-fold-runner" >/dev/null; then r=1; else r=0; fi
      echo "done ${a:-0} running $r $t | $l"
    ' 2>/dev/null) || { echo "$(date +%T) no answer from the Pi, retrying"; sleep "$POLL"; continue; }
    [ "$st" = "$last" ] || { echo "$(date +%T) $st"; last=$st; }
    case "$st" in
      "done 1"*) return 0 ;;
      *"running 0"*) echo "The run stopped without finishing. Its log:"; "${SSH[@]}" "$PI" 'tail -n 20 mercury-acq-fold.log mercury-acq-fold.console.log 2>/dev/null'; return 1 ;;
    esac
    sleep "$POLL"
  done
}

# Failed reports are uploaded too; only a successful upload makes them collected.
collect() {
  local out arch name status commit head
  out=$(mktemp "$W/result.XXXXXX")
  "${SCP[@]}" "$PI:mercury-acq-fold.txt" "$out" || return 1
  arch=$(sed -n '2p' "$out" | awk '{print $NF}' | tr -cd 'a-zA-Z0-9_'); arch=${arch:-unknown}
  status=$(sed -n 's/^ALL DONE exit=\([0-9][0-9]*\) .*/\1/p' "$out" | tail -n 1); RESULT_STATUS=${status:-1}
  name=pi-acq-fold-$arch-$(date -u +%Y%m%d-%H%M).txt
  [ "$RESULT_STATUS" -eq 0 ] || name=${name%.txt}-FAILED.txt
  cp "$out" "$name" || return 1
  echo "Copied to $name"
  sed -n '/^SUMMARY /p' "$name"
  commit=$(sed -n 's/^commit \([0-9a-f]\{40\}\)$/\1/p' "$out" | head -n 1); head=$(git ls-remote "$REPO" "refs/heads/$BRANCH" 2>/dev/null | cut -f1)
  STALE=0
  if [ -n "$head" ] && [ -n "$commit" ] && [ "$commit" != "$head" ]; then STALE=1; fi
  if [ -n "${PI_ACQ_FOLD_UPLOAD:-}" ]; then cp "$PI_ACQ_FOLD_UPLOAD" "$W/up.sh"; else curl -fsSL "$RAW/bench_upload.sh" -o "$W/up.sh"; fi || return 1
  bash "$W/up.sh" "$name" "$name" || return 1
  UPLOADED=$name
  "${SSH[@]}" "$PI" 'touch mercury-acq-fold.collected' || return 1
  if [ "$RESULT_STATUS" -ne 0 ]; then
    echo "The measurement failed; last 15 lines of $name:"
    tail -n 15 "$name"
  fi
}

RESULT_STATUS=0; STALE=0; UPLOADED=
if finished && ! collected; then
  echo "A finished run on $PI was never collected: collecting it."
  collect || exit 1
  if [ "$STALE" = 1 ]; then
    echo "That run measured an older commit: starting a new one."
    sleep 61
    start && wait_done && collect || exit 1
  fi
elif ! finished && running; then
  echo "A run is already going on $PI: waiting for it."
  wait_done && collect || exit 1
else
  start && wait_done && collect || exit 1
fi
echo "Uploaded: $UPLOADED"
echo "git fetch origin bench-results"
echo "git show FETCH_HEAD:results/$UPLOADED"
exit "$RESULT_STATUS"
