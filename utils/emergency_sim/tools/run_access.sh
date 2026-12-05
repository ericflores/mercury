#!/bin/sh
# Access modes (findings section 9): "oracle" (the simulator as it was), "legacy" (a Winlink
# user of today: his own, possibly stale, gateway list; no knowledge of the real link or of who
# is busy) and "calling" (proposal 40: one calling frequency per band and region).  HYPOTHETICAL
# throughout: N is not a count of any real event, every listed gateway is assumed to run Mercury
# (and, for calling, the protocol), and nothing here is a prediction.
#
# The Puerto Rico drill of section 7 (PRI, start 14:00 UTC, one 1,500-byte message per operator,
# first messages uniform in the first 2 h, 6 h simulated, 200 runs = seeds 1..200), N = 50 200 1000
# 5000, interference off and on (p_detect_busy 0.5, the defaults of section 8).
#
# From utils/emergency_sim:   sh tools/run_access.sh [calibration|main|sens|all]   (default all)
# About 3 hours at JOBS=4.  Writes results/access/ (not tracked; regenerate) and prints the tables.
set -eu
PY=${PY:-.venv/bin/python}
J=${JOBS:-4}
R=results/access
STAGE=${1:-all}
mkdir -p $R/configs

cfg() {   # name json
  echo "$2" > $R/configs/$1.json
}
drill() {   # dir n config-file [extra args]
  d=$1; n=$2; c=$3; shift 3
  $PY -m emergency_sim sweep --country PRI --operators "$n" --messages-per-operator 1 \
      --window-hours 2 --duration-hours 6 --hour 14 --runs 200 --jobs $J \
      --config "$c" --out "$d" "$@" > /dev/null
}

# ---------------------------------------------------------------------------------------------
# 0. Calibration against utils/access_pool_sim.py and utils/access_sim.py (4 gateways, 64 clients,
#    2 messages an hour each for 6 h, each client reaches each gateway with probability 0.6 at an
#    SNR from the pool model's mix, one message a session, 1 kB messages with the audit's session
#    times, no background load).  Not tuned to match: the rows after "base" change one thing each
#    to find out why the numbers differ.
calibration() {
  C=$R/calibration
  mkdir -p $C
  B='"reach_probability": 0.6, "background_load": 0, "message_bytes": 1024, "rate_interp": "linear",
     "max_messages_per_session": 1, "messages_per_operator_day": 12, "list_down_fraction": 0,
     "list_missing_fraction": 0, "p_gateways_hear": 0.5, "move_seconds": 2.0'
  cfg cal_legacy_blind        "{$B, \"access_mode\": \"legacy\"}"
  cfg cal_legacy_known        "{$B, \"access_mode\": \"legacy\", \"known_reach\": true}"
  cfg cal_legacy_blind_itf    "{$B, \"access_mode\": \"legacy\", \"interference\": true}"
  cfg cal_legacy_known_itf    "{$B, \"access_mode\": \"legacy\", \"known_reach\": true, \"interference\": true}"
  cfg cal_calling             "{$B, \"access_mode\": \"calling\"}"
  cfg cal_calling_noquit      "{$B, \"access_mode\": \"calling\", \"max_attempts\": 1000}"
  cfg cal_calling_fastknock   "{$B, \"access_mode\": \"calling\", \"max_attempts\": 1000, \"knock_backoff_seconds\": 10}"
  cfg cal_calling_poolanswer  "{$B, \"access_mode\": \"calling\", \"max_attempts\": 1000, \"knock_backoff_seconds\": 10, \"answer_max_seconds\": 2.3, \"answer_jitter_seconds\": 0, \"answer_sense_seconds\": 0}"
  for v in cal_legacy_blind cal_legacy_known cal_legacy_blind_itf cal_legacy_known_itf cal_calling \
           cal_calling_noquit cal_calling_fastknock cal_calling_poolanswer; do
    $PY -m emergency_sim sweep --synthetic-gateways 4 --operators 64 --duration-hours 6 --hour 0 \
        --runs 200 --jobs $J --config $R/configs/$v.json --out $C/$v > /dev/null
  done
}

# ---------------------------------------------------------------------------------------------
# 1. The main grid.  Variants (every one with list_age as named; "perfect" = a list with nothing
#    down and nothing missing):
main() {
  cfg oracle              '{}'
  cfg legacy_perfect      '{"access_mode": "legacy", "list_down_fraction": 0, "list_missing_fraction": 0}'
  for a in fresh week month; do
    cfg legacy_$a         "{\"access_mode\": \"legacy\", \"list_age\": \"$a\"}"
  done
  for a in fresh month; do
    cfg calling_all_$a    "{\"access_mode\": \"calling\", \"region\": \"all\", \"list_age\": \"$a\"}"
    cfg calling_cont_$a   "{\"access_mode\": \"calling\", \"region\": \"continent\", \"list_age\": \"$a\"}"
  done
  for itf in off on; do
    for v in oracle legacy_perfect legacy_fresh legacy_week legacy_month \
             calling_all_fresh calling_all_month calling_cont_fresh calling_cont_month; do
      c=$R/configs/$v.json
      if [ $itf = on ]; then
        c=$R/configs/${v}_itf.json
        $PY -c "import json,sys; d=json.load(open('$R/configs/$v.json')); d['interference']=True; json.dump(d,open('$c','w'))"
      fi
      for n in 50 200 1000 5000; do drill $R/$itf/$v $n $c; done
    done
  done
}

# ---------------------------------------------------------------------------------------------
# 2. Sensitivity at N = 1000 (interference off; the two requested ones also on) and the
#    decomposition of the legacy loss at N = 1000 and 5000 (interference off).
sens() {
  S=$R/sens
  base='"access_mode": "legacy", "list_age": "month"'
  for itf in off on; do
    if [ $itf = on ]; then I=', "interference": true'; else I=''; fi
    for p in 0.5 1.0; do
      cfg sens_pbk${p}_$itf "{$base, \"p_band_knowledge\": $p$I}"
      drill $S/$itf/legacy_month_pbk$p 1000 $R/configs/sens_pbk${p}_$itf.json
    done
    for p in 0 0.7; do
      cfg sens_hear${p}_$itf "{$base, \"p_hear_busy\": $p$I}"
      drill $S/$itf/legacy_month_hear$p 1000 $R/configs/sens_hear${p}_$itf.json
    done
    cfg sens_base_$itf "{$base$I}"
    drill $S/$itf/legacy_month_base 1000 $R/configs/sens_base_$itf.json
  done
  # not requested, run because they decide the reading: the distance noise, and the answer rule and
  # retry timing of the calling protocol
  for sg in 0.25 1.0; do
    cfg sens_sigma$sg "{$base, \"distance_noise_sigma\": $sg}"
    drill $S/off/legacy_month_sigma$sg 1000 $R/configs/sens_sigma$sg.json
  done
  cb='"access_mode": "calling", "region": "all", "list_age": "fresh"'
  cfg cs_base       "{$cb}"
  cfg cs_gg05       "{$cb, \"p_gateways_hear\": 0.5}"
  cfg cs_answer20   "{$cb, \"answer_max_seconds\": 20, \"answer_jitter_seconds\": 6, \"knock_timeout_seconds\": 30}"
  cfg cs_answer40   "{$cb, \"answer_max_seconds\": 20, \"answer_jitter_seconds\": 20, \"knock_timeout_seconds\": 45}"
  cfg cs_backoff20  "{$cb, \"knock_backoff_seconds\": 20}"
  cfg cs_backoff20_20 "{$cb, \"knock_backoff_seconds\": 20, \"max_attempts\": 100}"
  cfg cs_hear0      "{$cb, \"p_clients_hear\": 0}"
  cfg cs_hear5      "{$cb, \"p_clients_hear\": 0.5}"
  cfg cs_move2      "{$cb, \"move_seconds\": 2}"
  cfg cs_move10     "{$cb, \"move_seconds\": 10}"
  cfg cs_pbk1       "{$cb, \"p_band_knowledge\": 1.0}"
  cfg cs_knock16    "{$cb, \"knock_seconds\": 1.6}"
  for v in base gg05 answer20 answer40 backoff20 backoff20_20 hear0 hear5 move2 move10 pbk1 knock16; do
    drill $S/off/calling_$v 1000 $R/configs/cs_$v.json
  done
  # the legacy loss, step by step (list month, then a perfect list, then a client that calls only
  # gateways it reaches, then one that always judges the band right, then one that always hears busy)
  cfg d1 '{"access_mode": "legacy", "list_age": "month"}'
  cfg d2 '{"access_mode": "legacy", "list_down_fraction": 0, "list_missing_fraction": 0}'
  cfg d3 '{"access_mode": "legacy", "list_down_fraction": 0, "list_missing_fraction": 0, "known_reach": true}'
  cfg d4 '{"access_mode": "legacy", "list_down_fraction": 0, "list_missing_fraction": 0, "known_reach": true, "p_band_knowledge": 1.0}'
  cfg d5 '{"access_mode": "legacy", "list_down_fraction": 0, "list_missing_fraction": 0, "known_reach": true, "p_band_knowledge": 1.0, "p_hear_busy": 1.0}'
  for n in 1000 5000; do
    for v in d1 d2 d3 d4 d5; do drill $S/decomp/$v $n $R/configs/$v.json; done
  done
  # a hypothetical missing share (the notes give none): 10 and 20 % of live stations absent from
  # a month-old list, N = 1000, legacy and calling
  for m in 0.1 0.2; do
    cfg miss_legacy$m  "{\"access_mode\": \"legacy\", \"list_age\": \"month\", \"list_missing_fraction\": $m}"
    cfg miss_calling$m "{\"access_mode\": \"calling\", \"region\": \"all\", \"list_age\": \"month\", \"list_missing_fraction\": $m}"
    drill $S/off/legacy_month_missing$m 1000 $R/configs/miss_legacy$m.json
    drill $S/off/calling_all_month_missing$m 1000 $R/configs/miss_calling$m.json
  done
}

case $STAGE in
  calibration) calibration ;;
  main) main ;;
  sens) sens ;;
  all) calibration; main; sens ;;
esac
$PY tools/access_tables.py $R | tee $R/tables.md
