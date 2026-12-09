#!/bin/sh
# The session and throughput grids behind docs/improvements/CONNECTION-AUDIT-AND-PLAN.md
# (sections 4.4 to 4.7), over the protocol simulator: the ARQ code runs, frames
# are judged against each mode's decode point, the modem's DSP does not.
# Ten seeds a cell.  Run from the repository root:
#   sh docs/connection-audit-results/sessions/run.sh <output directory>
# The 64 kB rows of throughput-64k.txt came from carousel_bench built with
#   -DCAR_SIM_BYTES=65536 -DLIMIT_MS='(120ULL*60*1000)'
set -eu
out=${1:?output directory}
make -C tests winlink_bench carousel_bench >/dev/null
: > "$out/winlink.txt"; : > "$out/throughput-8k.txt"
for ch in cliff:20 cliff:10 cliff:5 cliff:0 cliff:-5 cliff:-10 fade:10:0.1 fade:10:1 fade:0:1 nvis asym:-8:15 asym:15:-8 cliff:15 cliff:-8; do
  for sc in check send:1024 recv:5000; do
    for s in 1 2 3 4 5 6 7 8 9 10; do tests/winlink_bench $s $ch $sc >> "$out/winlink.txt" 2>&1; done
  done
done
for bw in 2300 2750 500; do
  for ch in cliff:25 cliff:20 cliff:15 cliff:12 cliff:10 cliff:7 cliff:5 cliff:3 cliff:0 cliff:-3 cliff:-5 cliff:-7 cliff:-10 cliff:-12 \
            fade:20:0.1 fade:15:0.1 fade:10:0.1 fade:5:0.1 fade:0:0.1 fade:-5:0.1 fade:20:1 fade:15:1 fade:10:1 fade:5:1 fade:0:1 fade:-5:1; do
    for s in 1 2 3 4 5 6 7 8 9 10; do
      echo "bw=$bw $(CAR_BW=$bw tests/carousel_bench $s $ch 2>&1 | grep oneway)" >> "$out/throughput-8k.txt"
    done
  done
done
