#!/bin/bash
# usage: ab.sh VARIANT(off|on|none) FADING(none|preset) NO GAIN KB SEED...
# One TestMercuryARQTransfer session per seed, sock transport (paced), the
# Watterson engine; MERCURY_CHANSTATS=1 in every variant so that each DATAC16
# packet (decoded or not) leaves a line.  Variants: none = known bits off,
# chain off; off = MERCURY_KNOWN_BITS=1 (the branch before the chain: the
# baseline); on = MERCURY_KNOWN_BITS=1 and MERCURY_OSD=1.
# REPO: this repository; BIN: the mercury binary; OUT: where the logs go.
REPO=${REPO:-$(cd "$(dirname "$0")/../.." && pwd)}
BIN=${BIN:-$REPO/mercury}
R=${OUT:-$PWD/ab}
var=$1; fad=$2; no=$3; gain=$4; kb=$5; shift 5
cd $REPO/tests/integration
for seed in "$@"; do
  d=$R/$var/${fad}_no${no}_g${gain}_kb${kb}_s${seed}
  rm -rf $d; mkdir -p $d
  if [ "$fad" != none ]; then export MERCURY_CH_FADING=$fad; else unset MERCURY_CH_FADING; fi
  unset MERCURY_KNOWN_BITS MERCURY_OSD
  case $var in
    off) export MERCURY_KNOWN_BITS=1 ;;
    on)  export MERCURY_KNOWN_BITS=1 MERCURY_OSD=1 ;;
  esac
  if [ "$kb" != def ]; then export MERCURY_TEST_PAYLOAD_KB=$kb; else unset MERCURY_TEST_PAYLOAD_KB; fi
  start=$(date +%s)
  MERCURY_BIN=$BIN MERCURY_CH_ENGINE=watterson MERCURY_TEST_TRANSPORT=sock \
  MERCURY_TEST_PAYLOAD_RANDOM=1 MERCURY_TEST_SEED=$seed MERCURY_CH_GAIN=$gain \
  MERCURY_TEST_LOGDIR=$d MERCURY_CH_NO=$no MERCURY_CHANSTATS=1 \
    timeout 1500 go test -count=1 -timeout 24m -run '^TestMercuryARQTransfer$' -v ./... > $d/gotest.log 2>&1
  rc=$?
  end=$(date +%s)
  res=$(grep -E "^(--- )?(PASS|FAIL|ok)" $d/gotest.log | tail -1)
  dur=$(grep -oE "TestMercuryARQTransfer \([0-9.]+s\)" $d/gotest.log | grep -oE "[0-9.]+" | tail -1)
  c16ok=$(cat $d/*.timing.log 2>/dev/null | grep -c "chanstats: mode=23 ok=1")
  c16bad=$(cat $d/*.timing.log 2>/dev/null | grep -c "chanstats: mode=23 ok=0")
  kbrec=$(cat $d/*.timing.log 2>/dev/null | grep -c "rx known-bits recovered")
  chrec=$(cat $d/*.timing.log 2>/dev/null | grep -c "rx decode chain recovered")
  cad=$(grep -o "SOCKSIM cadence: .*" $d/gotest.log | tail -1 | sed 's/SOCKSIM cadence: //')
  dlate=$(cat $d/*.timing.log $d/*.log 2>/dev/null | grep -c "decoded too late\|ring full")
  echo "$var $fad No=$no gain=$gain kb=$kb seed=$seed rc=$rc test=${dur}s wall=$((end-start))s datac16_ok=$c16ok datac16_fail=$c16bad kb_recovered=$kbrec chain_recovered=$chrec cadence=[$cad] late_or_ringfull=$dlate $res"
done
