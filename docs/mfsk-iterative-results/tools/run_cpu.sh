#!/bin/bash
# CPU and timing on a machine with nothing else running, one process at a
# time: end to end at a point per channel near the loop's work (the switch
# off and on, the same bursts), a high-SNR point (a frame decoded on its
# first read: what the receiver spends on a decode, to compare with the
# Pi 4 figures in docs/CAROUSEL-ARQ.md), the reads mode on hopeless frames
# for the loop's own cost per read, and noise alone.  Usage: run_cpu.sh OUTDIR
set -e
R=$(cd "$(dirname "$0")/../../.." && pwd)
B=${B:-$R/utils/mfsk_iter_bench}
mkdir -p "$1" && cd "$1"
$B e2e awgn -12.5 300 103 cpu_awgn_-12.5.tsv > cpu_awgn_-12.5.log
$B e2e ccir-poor -15.9 300 122 cpu_ccir-poor_-15.9.tsv > cpu_ccir-poor_-15.9.log
$B e2e itur-mdv -16.9 300 132 cpu_itur-mdv_-16.9.tsv > cpu_itur-mdv_-16.9.log
$B e2e awgn -8 100 7 cpu_awgn_-8.tsv > cpu_awgn_-8.log
MITER_REF=0 MITER_CTRL=0 $B reads awgn -12.75 400 104 cpu_reads_awgn_-12.75.tsv > cpu_reads_awgn_-12.75.log
MITER_REF=0 MITER_CTRL=0 $B reads ccir-poor -14.9 300 123 cpu_reads_ccir-poor_-14.9.tsv > cpu_reads_ccir-poor_-14.9.log
$B noise 1800 11 > noise_1800s.log
