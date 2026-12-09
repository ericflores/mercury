#!/bin/bash
# pi_ldpc_one_decoder.sh -- run the LDPC identity tests of the upstream pull
# request "freedv: one LDPC decoder" on this board (meant for a Raspberry Pi
# 3B+ or 4 with 64-bit Raspberry Pi OS) and write one short report.
#
# Why: that pull request makes the flat decoder and its NEON kernel the only
# LDPC decoder on aarch64, and the current version of test_ldpc_flat (every
# kernel compared bit for bit with the stock decoder, all 25 codes) has only
# run under qemu-aarch64 and on Apple Silicon, never on a Cortex-A.
#
# Easiest: from the PC, which uploads the report to bench-results:
#   bash pi_job.sh pi_ldpc_one_decoder   (see utils/pi_job.sh)
# Or run it ON THE BOARD, no root needed:
#   curl -sL https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils/pi_ldpc_one_decoder.sh -o pi_ldpc_one_decoder.sh && bash pi_ldpc_one_decoder.sh
#
# It clones the pull request's head into ~/mercury-pr765 (pinned commit
# below), builds the modem library and four test programs, runs them, and
# writes ~/pr765-neon-report.txt. Expect 10 to 30 minutes on a Pi 3B+.
# FULL=1 also runs the whole unit suite (about an hour more on a Pi 3B+).
# Build packages: build-essential, git, make (as for Mercury itself).
set -u
COMMIT=cb2e2835a794ff0c8fe05c27e39e3b77ac07958b
REPO=https://github.com/Rhizomatica/mercury.git
DIR=$HOME/mercury-pr765
OUT=${REPORT:-$HOME/pr765-neon-report.txt}
JOBS=$(nproc 2>/dev/null || echo 2)

say() { echo "$*" | tee -a "$OUT"; }
sensors() {
  if command -v vcgencmd >/dev/null 2>&1; then
    say "SENSORS $1: $(vcgencmd measure_temp) $(vcgencmd get_throttled) $(vcgencmd measure_clock arm)"
  else
    say "SENSORS $1: vcgencmd not available"
  fi
}

: > "$OUT"
say "pr765 NEON identity report, $(date -u +%Y-%m-%dT%H:%M:%SZ)"
say "commit: $COMMIT"
say "machine: $(uname -m), kernel $(uname -r)"
say "cpu: $(grep -m1 -E 'Model name|^model name' /proc/cpuinfo | cut -d: -f2- | sed 's/^ *//') $(tr -d '\0' < /proc/device-tree/model 2>/dev/null)"
say "cpu features: $(grep -m1 -E '^Features' /proc/cpuinfo | cut -d: -f2- | sed 's/^ *//')"
say "compiler: $(gcc --version | head -1)"
sensors start

if [ ! -d "$DIR/.git" ]; then
  git clone -q "$REPO" "$DIR" || { say "FAIL clone"; exit 1; }
fi
cd "$DIR" || exit 1
git fetch -q "$REPO" "$COMMIT" 2>/dev/null || git fetch -q "$REPO" refs/pull/765/head
git checkout -q --detach "$COMMIT" || { say "FAIL checkout $COMMIT"; exit 1; }
say "checked out: $(git log --oneline -1)"

if ! make -C modem/freedv libfreedvdata.a -j"$JOBS" > "$HOME/pr765-build.log" 2>&1; then
  say "FAIL library build, see ~/pr765-build.log"; tail -20 "$HOME/pr765-build.log" | tee -a "$OUT"; exit 1
fi
say "library built; kernel objects: $(ls modem/freedv/ldpc_simd_*.o 2>/dev/null | xargs -n1 basename | tr '\n' ' ')"
T="test_ldpc_flat test_ldpc_one_decoder test_ldpc_early_stop test_freedv_harq"
if ! make -C tests $T >> "$HOME/pr765-build.log" 2>&1; then
  say "FAIL test build, see ~/pr765-build.log"; tail -20 "$HOME/pr765-build.log" | tee -a "$OUT"; exit 1
fi
sensors "after build"

status=0
for t in $T; do
  start=$(date +%s)
  (cd tests && "./$t") > "$HOME/pr765-$t.log" 2>&1; rc=$?
  [ $rc -eq 0 ] || status=1
  say "TEST $t exit=$rc seconds=$(( $(date +%s) - start ))"
  grep -E '^# |^[0-9]+ Tests [0-9]+ Failures|:FAIL' "$HOME/pr765-$t.log" | sed 's/^/  /' | tee -a "$OUT"
  sensors "after $t"
done

if [ "${FULL:-0}" = 1 ]; then
  start=$(date +%s)
  make -C tests test > "$HOME/pr765-suite.log" 2>&1; rc=$?
  [ $rc -eq 0 ] || status=1
  say "SUITE exit=$rc seconds=$(( $(date +%s) - start )) programs=$(grep -c '^--- Running' "$HOME/pr765-suite.log") $(grep -E '^[0-9]+ Tests [0-9]+ Failures' "$HOME/pr765-suite.log" | awk '{t+=$1;f+=$3} END{print "tests="t" failures="f}')"
  grep -E ':FAIL|TESTS FAILED' "$HOME/pr765-suite.log" | head -20 | sed 's/^/  /' | tee -a "$OUT"
  sensors "after suite"
fi

say "ALL DONE status=$([ $status -eq 0 ] && echo PASS || echo FAIL)"
echo
echo "Report: $OUT  (paste it back, or upload it as before)"
