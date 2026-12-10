#!/bin/bash
# bench_queue.sh -- one pass over the job queue on the fork's bench-queue
# branch: runs each job that has not run yet on the board with pi_job.sh,
# which uploads the report to bench-results.  Meant to be started every few
# minutes by a systemd user timer (utils/bench_queue_install.sh installs it).
#
# The queue is a branch of the fork with one file per job in queue/:
#
#   queue/20261210-1810-pi_ldpc_one_decoder.job
#       job=pi_ldpc_one_decoder          script utils/<job>.sh, required
#       ref=<40 hex digits>              commit to take the script from;
#                                        default: the development branch
#       args=FULL=1 ACQ_FOLD_IDLE_S=120  environment for the job, optional
#
# A job runs once: its file name is its id, and ids that have run are kept in
# the state directory.  To run it again, add a job with a new name.
#
# What this script accepts, so the queue cannot say anything else:
#   - job names that match the pattern in ~/.config/mercury-bench/job_pattern
#     (default ^pi_[a-z0-9_]+$), file names of letters, digits and . _ -
#   - ref: 40 lowercase hex digits
#   - args: NAME=value words, NAME FULL, ACQ_FOLD_*, FFTW_* or MERCURY_*,
#     values of letters, digits and _ . , : / + -
# Anything else is skipped and reported, never run.
#
# The board is the one pi_job.sh remembers (~/.mercury-pi-host).  Nothing here
# reads or sends the board's address.  A job that cannot start (the board is
# off, ssh fails) is tried on three passes; then a status report is uploaded
# in its place, so the one who queued it sees what happened.
#
# Stop it: systemctl --user stop bench-queue.timer
# Log: ~/.local/state/mercury-bench/queue.log, one log a job in logs/.
#
# For tests: BENCH_QUEUE_REPO, BENCH_QUEUE_HOME, BENCH_QUEUE_STATE,
# BENCH_QUEUE_CONF, BENCH_QUEUE_TIMEOUT.
set -u
BASE=${BENCH_QUEUE_HOME:-$HOME/.local/share/mercury-bench}
STATE=${BENCH_QUEUE_STATE:-$HOME/.local/state/mercury-bench}
CONF=${BENCH_QUEUE_CONF:-$HOME/.config/mercury-bench}
REPO=${BENCH_QUEUE_REPO:-https://github.com/ericflores/mercury.git}
BRANCH=bench-queue
RAW_AT='https://raw.githubusercontent.com/ericflores/mercury/%s/utils'
MAX_TRIES=3
JOB_TIMEOUT=${BENCH_QUEUE_TIMEOUT:-21600}
VAR_RE='^(FULL|ACQ_FOLD_[A-Z0-9_]+|FFTW_[A-Z0-9_]+|MERCURY_[A-Z0-9_]+)$'

mkdir -p "$STATE/done" "$STATE/tries" "$STATE/logs" "$CONF" || exit 1
exec 9>"$STATE/lock"
flock -n 9 || exit 0                     # a pass is still running
log() { echo "$(date -u +%FT%TZ) $*" >> "$STATE/queue.log"; }

JOB_RE=$(head -n 1 "$CONF/job_pattern" 2>/dev/null)
JOB_RE=${JOB_RE:-'^pi_[a-z0-9_]+$'}

# Home directory paths never leave this machine.
scrub() { sed "s|$HOME|~|g; s|/home/[^/[:space:]]*|~|g"; }

status_report() {   # id, job, why
  local f; f=$(mktemp)
  {
    echo "queue job $1: $3"
    echo "job: $2   date: $(date -u +%FT%TZ)   tries: $(cat "$STATE/tries/$1" 2>/dev/null || echo 0)"
    echo "--- last 40 lines of the run"
    tail -n 40 "$STATE/logs/$1.log" 2>/dev/null
  } | scrub > "$f"
  bash "$BASE/bench_upload.sh" "$f" "queue-$1-status.txt" >> "$STATE/logs/$1.log" 2>&1 \
    || log "$1: the status report could not be uploaded"
  rm -f "$f"
}

parse_job() {       # file; sets J_JOB J_REF J_ARGS; 1 if anything is off
  J_JOB=; J_REF=; J_ARGS=
  local line key val a name
  while IFS= read -r line || [ -n "$line" ]; do
    case $line in ''|'#'*) continue;; esac
    key=${line%%=*}; val=${line#*=}
    case $key in
      job) J_JOB=$val;;
      ref) J_REF=$val;;
      args) J_ARGS=$val;;
      *) return 1;;
    esac
  done < "$1"
  [[ $J_JOB =~ $JOB_RE ]] || return 1
  [ -z "$J_REF" ] || [[ $J_REF =~ ^[0-9a-f]{40}$ ]] || return 1
  for a in $J_ARGS; do
    [[ $a =~ ^([A-Z][A-Z0-9_]*)=([A-Za-z0-9_.,:/+-]*)$ ]] || return 1
    name=${BASH_REMATCH[1]}
    [[ $name =~ $VAR_RE ]] || return 1
  done
  return 0
}

work=$STATE/queue-clone
if [ -d "$work/.git" ]; then
  git -C "$work" fetch -q --depth 1 "$REPO" "$BRANCH" 2>/dev/null \
    && git -C "$work" reset -q --hard FETCH_HEAD || { log "cannot fetch $BRANCH"; exit 0; }
else
  rm -rf "$work"
  git clone -q --depth 1 -b "$BRANCH" "$REPO" "$work" 2>/dev/null || { log "cannot clone $BRANCH"; exit 0; }
fi

for f in $(ls "$work"/queue/*.job 2>/dev/null | sort); do
  id=$(basename "$f" .job)
  [[ $id =~ ^[A-Za-z0-9._-]+$ ]] || continue
  [ -e "$STATE/done/$id" ] && continue

  : > "$STATE/logs/$id.log"
  if ! parse_job "$f"; then
    log "$id: refused (not an accepted job file)"
    echo "refused: the file is not in the accepted format" >> "$STATE/logs/$id.log"
    status_report "$id" "${J_JOB:-?}" "refused, not an accepted job file"
    touch "$STATE/done/$id"; continue
  fi

  tries=$(( $(cat "$STATE/tries/$id" 2>/dev/null || echo 0) + 1 ))
  echo "$tries" > "$STATE/tries/$id"
  log "$id: running $J_JOB (try $tries)"
  env_raw=()
  [ -z "$J_REF" ] || env_raw=("PI_JOB_RAW=$(printf "$RAW_AT" "$J_REF")")
  env "${env_raw[@]}" PI_JOB_UPLOAD="$BASE/bench_upload.sh" PI_JOB_ARGS="$J_ARGS" \
      timeout "$JOB_TIMEOUT" bash "$BASE/pi_job.sh" "$J_JOB" > "$STATE/logs/$id.log" 2>&1
  rc=$?
  if grep -q '^Uploaded: results/' "$STATE/logs/$id.log"; then
    log "$id: finished, report uploaded (exit $rc)"
    touch "$STATE/done/$id"
  elif [ "$tries" -ge "$MAX_TRIES" ]; then
    log "$id: gave up after $tries tries (exit $rc)"
    status_report "$id" "$J_JOB" "did not run: exit $rc after $tries tries"
    touch "$STATE/done/$id"
  else
    log "$id: no report yet (exit $rc), will try again"
  fi
done
exit 0
