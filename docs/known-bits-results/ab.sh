#!/bin/bash
# usage: ab.sh VARIANT(off|on) FADING(none|preset) NO KB SEED...
# One TestMercuryARQTransfer session per seed, sock transport (paced), the
# Watterson engine, gain 0.3; MERCURY_CHANSTATS=1 in both variants so that
# every DATAC16 packet (decoded or not) leaves a line.
# REPO: this repository (default: two levels up); BIN: the mercury binary
# (default $REPO/mercury); OUT: where the logs go (default ./ab).
REPO=${REPO:-$(cd "$(dirname "$0")/../.." && pwd)}
BIN=${BIN:-$REPO/mercury}
R=${OUT:-$PWD/ab}
var=$1; fad=$2; no=$3; kb=$4; shift 4
cd $REPO/tests/integration
for seed in "$@"; do
  d=$R/$var/${fad}_no${no}_kb${kb}_s${seed}
  rm -rf $d; mkdir -p $d
  if [ "$fad" != none ]; then export MERCURY_CH_FADING=$fad; else unset MERCURY_CH_FADING; fi
  if [ "$var" = on ]; then export MERCURY_KNOWN_BITS=1; else unset MERCURY_KNOWN_BITS; fi
  if [ "$kb" != def ]; then export MERCURY_TEST_PAYLOAD_KB=$kb; else unset MERCURY_TEST_PAYLOAD_KB; fi
  start=$(date +%s)
  MERCURY_BIN=$BIN MERCURY_CH_ENGINE=watterson MERCURY_TEST_TRANSPORT=sock \
  MERCURY_TEST_PAYLOAD_RANDOM=1 MERCURY_TEST_SEED=$seed MERCURY_CH_GAIN=0.3 \
  MERCURY_TEST_LOGDIR=$d MERCURY_CH_NO=$no MERCURY_CHANSTATS=1 \
    timeout 1500 go test -count=1 -timeout 24m -run '^TestMercuryARQTransfer$' -v ./... > $d/gotest.log 2>&1
  rc=$?
  end=$(date +%s)
  res=$(grep -E "^(--- )?(PASS|FAIL|ok)" $d/gotest.log | tail -1)
  dur=$(grep -oE "TestMercuryARQTransfer \([0-9.]+s\)" $d/gotest.log | grep -oE "[0-9.]+" | tail -1)
  c16ok=$(cat $d/*.timing.log 2>/dev/null | grep -c "chanstats: mode=23 ok=1")
  c16bad=$(cat $d/*.timing.log 2>/dev/null | grep -c "chanstats: mode=23 ok=0")
  kbrec=$(cat $d/*.timing.log 2>/dev/null | grep -c "rx known-bits recovered")
  kbtypes=$(cat $d/*.timing.log 2>/dev/null | grep -o "rx known-bits recovered [A-Z]*" | awk '{print $4}' | sort | uniq -c | tr -s ' ' | tr '\n' ',')
  cad=$(grep -o "SOCKSIM cadence: .*" $d/gotest.log | tail -1 | sed 's/SOCKSIM cadence: //')
  dlate=$(cat $d/*.timing.log $d/*.log 2>/dev/null | grep -c "decoded too late\|ring full")
  echo "$var $fad No=$no kb=$kb seed=$seed rc=$rc test=${dur}s wall=$((end-start))s datac16_ok=$c16ok datac16_fail=$c16bad kb_recovered=$kbrec [$kbtypes] cadence=[$cad] late_or_ringfull=$dlate $res"
done
