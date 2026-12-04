#!/bin/bash
# pi_bench.sh -- every timing this programme needs from a Raspberry Pi, in one
# unattended run (proposals 23 and 39; the Pi Zero 2 W class, Cortex-A53).
#
#   bash pi_bench.sh            # runs in the background, about 30-60 min
#
# Writes ~/mercury-pi-results.txt (and a .log beside it).  When the file ends
# with "ALL DONE", send that file back.  Nothing outside ~/mercury-pi is
# changed, except installing git and a compiler if they are missing.
set -u
OUT=$HOME/mercury-pi-results.txt
LOG=$HOME/mercury-pi-results.log
DIR=$HOME/mercury-pi
BRANCH=claude/mercury-adaptive-modem-o5hsi7

if [ "${PI_BENCH_CHILD:-}" != 1 ]; then
  PI_BENCH_CHILD=1 nohup bash "$0" > "$LOG" 2>&1 &
  echo "Started in the background. Results: $OUT"
  echo "You can close this window. When the file ends with ALL DONE, send it back."
  exit 0
fi

say() { echo "$*" | tee -a "$OUT"; }
run() { say ""; say "### $*"; ( eval "$@" ) 2>&1 | tee -a "$OUT"; }

: > "$OUT"
say "# mercury pi_bench $(date -u +%Y-%m-%dT%H:%M:%SZ)"
run "uname -a"
run "grep -m1 -i model /proc/cpuinfo; grep -c ^processor /proc/cpuinfo; lscpu | grep -i -E 'model name|max mhz|flags|features' | head -4"
run "free -h | head -2; df -h \$HOME | tail -1"
run "cat /etc/os-release | head -2; getconf LONG_BIT; gcc --version | head -1"
command -v vcgencmd >/dev/null && run "vcgencmd measure_temp; vcgencmd get_throttled; vcgencmd measure_clock arm"

if ! command -v git >/dev/null || ! command -v gcc >/dev/null || ! command -v make >/dev/null; then
  run "sudo apt-get update -qq && sudo apt-get install -y -qq git build-essential"
fi

run "rm -rf $DIR && git clone -q --depth 1 -b $BRANCH https://github.com/ericflores/mercury.git $DIR && git -C $DIR log --oneline -1"
cd "$DIR" || { say "clone failed"; exit 1; }
run "make -C modem/freedv libfreedvdata.a -j4 > /dev/null && echo lib ok"
run "make -C utils ldpc_speed rxcost_bench rx_bench mfsk_iter_bench -j4 > /dev/null && echo tools ok"
cd utils || exit 1

# 1. The LDPC decoder alone, per code: a frame that fails and one that converges (proposal 39)
run "./ldpc_speed 2.5 1"
# 2. The idle receiver per mode, % of one core (upstream issue 162)
run "./rxcost_bench 20"
# 3. Receiver CPU per frame with the fallback attempts (09 + 19) and early termination (23)
run "RX_BENCH_TIME=1 ./rx_bench DATAC1  20 -1 1 1 awgn stock,t4f3,t4f3+cp4,es,t4f3+cp4+es"
run "RX_BENCH_TIME=1 ./rx_bench DATAC3  20 -5 -3 1 awgn stock,t4f3,t4f3+cp4"
run "RX_BENCH_TIME=1 ./rx_bench DATAC16 30 -13 -11 1 awgn stock,t4,t4+cp4"
run "RX_BENCH_TIME=1 ./rx_bench DATAC17 10 2 4 1 awgn stock,t4f3+cp4,es"
# 4. The MFSK floor with and without the demodulator-decoder loop (proposal 38), CPU per burst
run "./mfsk_iter_bench e2e awgn -12.5 40 101 $HOME/mercury-pi-mfsk.tsv && tail -5 $HOME/mercury-pi-mfsk.tsv"
run "awk -F'\t' 'NR>1 && \$1 !~ /^#/ {n++; a+=\$10; b+=\$11} END {if (n) printf \"mfsk e2e: %d bursts, CPU per burst off %.1f ms, on %.1f ms\n\", n, a/n/1000, b/n/1000}' $HOME/mercury-pi-mfsk.tsv"
command -v vcgencmd >/dev/null && run "vcgencmd measure_temp; vcgencmd get_throttled"
say ""
say "ALL DONE $(date -u +%Y-%m-%dT%H:%M:%SZ)"
