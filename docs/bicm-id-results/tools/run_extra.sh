#!/bin/bash
# After the main runs: control frames with known bits pinned -- CALL/ACCEPT
# layout (ctl, ACCEPT's 81 certain bits) and the floor POLL layout (poll,
# POLL's 37 bits).  Controls on every second reached frame.
cd "$(dirname "$0")/.."
while pgrep -f run_main.sh >/dev/null; do sleep 10; done
B=$(pwd)/tools/bicm_bench.main
{
echo "ctl awgn -13 900 305 ctl 8"
echo "ctl awgn -12.5 800 303 ctl 8"
echo "ctl ccir-poor -13.9 650 324 ctl 8"
echo "ctl itur-mdv -14.9 500 334 ctl 8"
echo "poll awgn -13 900 505 poll 8"
echo "poll ccir-poor -13.9 650 524 poll 8"
echo "poll itur-mdv -14.9 500 534 poll 8"
} | xargs -P 2 -L 1 bash -c 'cd $0 && BICM_CODE=$6 BICM_CTRL=2 BICM_OSD800=1000000000 '$B' run $1 $2 $3 $4 $5 ${1}_${2}_s$4.tsv > ${1}_${2}_s$4.log 2>&1'
