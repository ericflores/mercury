#!/bin/bash
# pi_ldpc_flat.sh -- proposal 39 stage 1 on a Raspberry Pi: the stock LDPC
# decoder against the flat one (bit-identical), same inputs, one core.
# Runs in the background; result in ~/mercury-pi-flat.txt, ends with ALL DONE.
set -u
OUT=$HOME/mercury-pi-flat.txt; DIR=$HOME/mercury-pi
if [ "${PI_FLAT_CHILD:-}" != 1 ]; then
  PI_FLAT_CHILD=1 nohup bash "$0" > "$OUT.log" 2>&1 &
  echo "Started. Result: $OUT (wait for ALL DONE)"; exit 0
fi
{
  date -u; vcgencmd measure_temp 2>/dev/null; vcgencmd get_throttled 2>/dev/null
  rm -rf $DIR && git clone -q --depth 1 -b claude/mercury-adaptive-modem-o5hsi7 https://github.com/ericflores/mercury.git $DIR && git -C $DIR log --oneline -1
  cd $DIR && make -C modem/freedv libfreedvdata.a -j4 >/dev/null && make -C utils ldpc_speed >/dev/null && cd utils || exit 1
  for i in 1 2; do ./ldpc_speed 2.5 1; ./ldpc_speed 2.5 1 flat; done
  vcgencmd measure_temp 2>/dev/null; vcgencmd get_throttled 2>/dev/null; vcgencmd measure_clock arm 2>/dev/null
  echo "ALL DONE $(date -u)"
} > "$OUT" 2>&1
