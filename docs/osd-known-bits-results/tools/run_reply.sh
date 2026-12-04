#!/bin/bash
# usage: run_sessions.sh FADING NO KB SEED...   (FADING "none" for white noise)
R=${OSDM_OUT:-./osdm-results}
cd "${OSDM_TREE:?set OSDM_TREE to a scratch worktree with scratch_instrumentation.diff applied}"/tests/integration
fad=$1; no=$2; kb=$3; shift 3
for seed in "$@"; do
  d=$R/partA_extra/reply_${fad}_no${no}_kb${kb}_s${seed}
  mkdir -p $d
  extra=""
  if [ "$fad" != none ]; then export MERCURY_CH_FADING=$fad; else unset MERCURY_CH_FADING; fi
  MERCURY_CH_ENGINE=watterson MERCURY_TEST_TRANSPORT=sock MERCURY_TEST_PAYLOAD_RANDOM=1 MERCURY_TEST_SEED=$seed \
  MERCURY_CH_GAIN=0.3 MERCURY_TEST_PAYLOAD_KB=$kb MERCURY_TEST_LOGDIR=$d MERCURY_CH_NO=$no MERCURY_TEST_REPLY_B=4096 MERCURY_TEST_DISCONNECT_BY=A \
    timeout 1200 go test -count=1 -timeout 20m -run '^TestMercuryARQTransfer$' -v ./... > $d/gotest.log 2>&1
  echo "$d $(tail -1 $d/gotest.log)"
done
