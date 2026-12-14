#!/bin/sh
# Reproduce every figure of docs/connection-audit-results/knock/mfsk/ (proposal 36, phase 1: the knock and its reply).
#
#   sh docs/connection-audit-results/knock/mfsk/REPRODUCE.sh [all|build|checks|noise|bursts|trains|latency|report]
#
# Run from the repository root.  Each step uses one process; run the steps in two terminals if you
# want two at a time (noise and bursts are independent of trains; latency needs noise first).
# Time on one 3 GHz core (this machine, shared): noise 72 h of audio 7 min, trains about 75 min
# (156k + 78k knock-train records, 78k + 156k CQ, reply and fading records), bursts about 25 min, the
# self-checks and the standard-detector trap about 10 min, the report a few minutes.  The binary
# train records ($KNOCK_TRAINS, about 1.3 GB) are not committed: this regenerates them, and the
# text under raw/ and tables/ is what the commit keeps.
set -e
RES=docs/connection-audit-results/knock/mfsk
RAW=$RES/raw
export KNOCK_TRAINS=${KNOCK_TRAINS:-/tmp/knock_trains}
T=$KNOCK_TRAINS
B=./utils/knock_bench
mkdir -p "$RAW" "$RES/tables" "$T"
what=${1:-all}

build() {
  make -C modem/freedv libfreedvdata.a -j2
  make -C utils knock_bench
}

# self-checks 1 and 2, the crest factors, the reply's tone list, the standard detector's trap (A)
checks() {
  $B check1 100 > $RAW/check1.txt
  $B check2 3000 300 > $RAW/check2.txt
  $B crest > $RAW/crest.txt
  $B replylist 3 100000 400 > $RAW/replylist_xmax3.txt
  $B trap 600 > $RAW/trap.txt
}

# false holds on noise: 24 h of calibration noise (seed 11) and 48 h of evaluation noise (seed 22)
noise() {
  $B stream noise 24 11 clean $RAW/noise_cal_24h_seed11.txt
  $B stream noise 48 22 clean $RAW/noise_eval_48h_seed22.txt
  python3 utils/knock_report.py thresholds > /dev/null
}

# false holds on other signals, clean and at +5 / -5 dB; continuous signals at the stated SNR
bursts() {
  for s in ack break nav hail16 knock reply; do
    $B stream $s 1.5 31 clean $RAW/burst_${s}_clean.txt
    $B stream $s 1.5 32 5 $RAW/burst_${s}_snr+5.txt
    $B stream $s 1.5 33 -5 $RAW/burst_${s}_snr-5.txt
  done
  for s in datac1 datac3 datac4 datac16 datac17 datac15 qam16c2 mfsk; do
    $B stream $s 1.0 41 clean $RAW/burst_${s}_clean.txt
    $B stream $s 1.0 42 5 $RAW/burst_${s}_snr+5.txt
    $B stream $s 1.0 43 -5 $RAW/burst_${s}_snr-5.txt
  done
  $B stream rndmfsk 12 51 10 $RAW/burst_rndmfsk_snr+10.txt
  $B stream rndmfsk 12 52 -5 $RAW/burst_rndmfsk_snr-5.txt
  for s in carrier fsk4545; do
    $B stream $s 0.5 61 6 $RAW/burst_${s}_snr+6.txt
    $B stream $s 0.5 62 20 $RAW/burst_${s}_snr+20.txt
  done
}

# trains: role 1 calibration (thresholds are chosen on these), role 2 evaluation (every figure), role 3 the
# high-SNR check, role 4 decision times, role 5 fading
trains() {
  $B trains $T/knock_dir_awgn_cal.bin list=knock pop=dir chan=awgn snr=-16:-4:1 foff=0,25,50,-50 n=1500 role=1
  $B trains $T/knock_dir_awgn_eval.bin list=knock pop=dir chan=awgn snr=-16:-4:1 foff=0,25,50,-50 n=3000 role=2
  $B trains $T/knock_cq_awgn_cal.bin list=knock pop=cq chan=awgn snr=-16:-4:1 foff=0,25,50,-50 n=500 role=1
  $B trains $T/knock_cq_awgn_eval.bin list=knock pop=cq chan=awgn snr=-16:-4:1 foff=0,25,50,-50 n=1000 role=2
  $B trains $T/reply_dir_awgn_cal.bin list=reply pop=dir nk=1 snr=-16:-4:1 foff=0,25 n=1500 role=1
  $B trains $T/reply_dir_awgn_eval.bin list=reply pop=dir nk=1 snr=-16:-4:1 foff=0,25 n=3000 role=2
  for ch in flat1 flat0.1 ccir-poor ccir-good; do
    $B trains $T/knock_dir_$ch.bin list=knock pop=dir chan=$ch snr=-12,-9,-6,-3 foff=0,25 n=400 role=5
  done
  $B trains $T/check3.bin list=knock pop=dir snr=10 foff=0,25,50,-50 n=1000 role=3
  # the AWGN curve below -16 dB, for the closed form of a fade that does not change during a knock (e_fading.txt)
  $B trains $T/knock_dir_awgn_low.bin list=knock pop=dir chan=awgn snr=-28:-17:1 foff=0,25 n=1500 role=2
}

# decision times: needs the stage-1 thresholds (the 1 false hold an hour row of tables/thresholds.json)
latency() {
  THR=$(python3 - <<'PY'
import json
t = json.load(open('docs/connection-audit-results/knock/mfsk/tables/thresholds.json'))['hail']
print(','.join(str(t[v]['1.0']) for v in ('c12', 'c16', 'z12', 'z16')))
PY
)
  $B trains $T/latency.bin list=knock pop=dir chan=awgn snr=-16:-6:2 foff=0,25 n=800 role=4 thr=$THR
}

report() {
  for c in thresholds stage1 bursts stage2 ident fading reply latency trap checks compare; do
    python3 utils/knock_report.py $c > /dev/null
  done
}

case $what in
  build) build ;;
  checks) checks ;;
  noise) noise ;;
  bursts) bursts ;;
  trains) trains ;;
  latency) latency ;;
  report) report ;;
  all) build; checks; noise; bursts; trains; latency; report ;;
  *) echo "usage: $0 [all|build|checks|noise|bursts|trains|latency|report]"; exit 2 ;;
esac
