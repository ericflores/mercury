#!/bin/bash
# usage: ab_floor.sh VARIANT FADING NO PAYLOAD_B SEED...
#   VARIANT off | on | onA | onB   (onA: the switch on station A, the caller,
#                                   only; onB: on B, the callee, only)
#   FADING  none | a Watterson preset (ccir-poor, ...)
#   NO      noise density, dB/Hz (MERCURY_CH_NO)
# One TestMercuryARQTransfer session per seed, sock transport (paced), the
# Watterson engine, gain 0.3.  Prints one summary line per session.
# REPO: this repository (default: three levels up); BIN: the mercury binary
# (default $REPO/mercury); OUT: where the logs go (default ./abfloor).
REPO=${REPO:-$(cd "$(dirname "$0")/../../.." && pwd)}
BIN=${BIN:-$REPO/mercury}
R=${OUT:-$PWD/abfloor}
var=$1; fad=$2; no=$3; pb=$4; shift 4
mkdir -p $R
WRAP=$R/kb_on_wrapper.sh
printf '#!/bin/sh\nMERCURY_KNOWN_BITS=1 exec %s "$@"\n' "$BIN" > $WRAP
chmod +x $WRAP
cd $REPO/tests/integration
for seed in "$@"; do
  d=$R/$var/${fad}_no${no}_b${pb}_s${seed}
  rm -rf $d; mkdir -p $d
  unset MERCURY_KNOWN_BITS MERCURY_TEST_BIN_A MERCURY_TEST_BIN_B MERCURY_CH_FADING
  if [ "$fad" != none ]; then export MERCURY_CH_FADING=$fad; fi
  case $var in
    on)  export MERCURY_KNOWN_BITS=1 ;;
    onA) export MERCURY_TEST_BIN_A=$WRAP ;;
    onB) export MERCURY_TEST_BIN_B=$WRAP ;;
  esac
  start=$(date +%s)
  MERCURY_BIN=$BIN MERCURY_CH_ENGINE=watterson MERCURY_TEST_TRANSPORT=sock \
  MERCURY_TEST_PAYLOAD_RANDOM=1 MERCURY_TEST_SEED=$seed MERCURY_CH_GAIN=0.3 \
  MERCURY_TEST_PAYLOAD_B=$pb MERCURY_TEST_LOGDIR=$d MERCURY_CH_NO=$no \
    timeout 1500 go test -count=1 -timeout 24m -run '^TestMercuryARQTransfer$' -v ./... > $d/gotest.log 2>&1
  rc=$?
  end=$(date +%s)
  res=$(grep -E "^(--- )?(PASS|FAIL|ok)" $d/gotest.log | tail -1)
  dur=$(grep -oE "TestMercuryARQTransfer \([0-9.]+s\)" $d/gotest.log | grep -oE "[0-9.]+" | tail -1)
  lvl=$(grep -o "SOCKSIM burst/noise: .*" $d/gotest.log | tail -1 | sed 's/SOCKSIM burst\/noise: //')
  kbA=$(grep -c "rx known-bits recovered" $d/A.timing.log 2>/dev/null)
  kbB=$(grep -c "rx known-bits recovered" $d/B.timing.log 2>/dev/null)
  kbtypes=$(cat $d/*.timing.log 2>/dev/null | grep -o "rx known-bits recovered [A-Z]* (mode [0-9]*" | awk '{print $4"/"$6}' | sort | uniq -c | tr -s ' ' | tr '\n' ',')
  conn=$(grep -oE "CONNECTED after [0-9.]+ s" $d/gotest.log | grep -oE "[0-9.]+" | head -1)
  inb=$(grep -o "SOCKSIM measured SNR3k: .*" $d/gotest.log | grep -oE "in-burst -?[0-9.]+ dB" | grep -oE "\-?[0-9.]+" | tr '\n' '/')
  cad=$(grep -o "SOCKSIM cadence: .*" $d/gotest.log | tail -1 | sed 's/SOCKSIM cadence: //')
  echo "$var $fad No=$no B=$pb seed=$seed rc=$rc test=${dur}s connected=${conn}s wall=$((end-start))s kb_recovered A=$kbA B=$kbB [$kbtypes] inburst=$inb cadence=[$cad] $res"
done
