#!/bin/sh
# Interference HYPOTHESIS (off by default; no data calibrates it), applied to the
# hypothetical Puerto Rico drill of the findings document (section 8): PRI, 14:00 UTC,
# N operators (N is an assumption, not a count of any real event), one message each,
# first messages uniform in the first 2 h, 6 h simulated, 200 runs a cell (seeds 1..200),
# default choice rule (weighted_all); top_k is not used.
#   off:           interference false (the model of section 7)
#   p0.5_c6:       interference true, p_detect_busy 0.5, capture_db 6 (the defaults), N = 50 200 1000 5000
#   p*_c*:         the other eight (p_detect_busy 0 0.5 1) x (capture_db 3 6 10) cells, N = 1000 5000
# From utils/emergency_sim:  sh tools/run_interference.sh      (about 40 minutes with JOBS=4)
# Writes results/interference/ (not committed) and prints the tables (tools/interference_tables.py).
set -eu
PY=${PY:-.venv/bin/python}
J=${JOBS:-4}
R=results/interference
mkdir -p $R/configs
sweep() {   # dir n config-file
  $PY -m emergency_sim sweep --country PRI --operators "$2" --messages-per-operator 1 \
      --window-hours 2 --duration-hours 6 --hour 14 --runs 200 --jobs $J \
      --config "$3" --out "$1" > /dev/null
}
echo '{}' > $R/configs/off.json
for n in 50 200 1000 5000; do sweep $R/off $n $R/configs/off.json; done
for p in 0 0.5 1; do
  for c in 3 6 10; do
    echo "{\"interference\": true, \"p_detect_busy\": $p, \"capture_db\": $c}" > $R/configs/p${p}_c${c}.json
    if [ "$p" = 0.5 ] && [ "$c" = 6 ]; then ns="50 200 1000 5000"; else ns="1000 5000"; fi
    for n in $ns; do sweep $R/p${p}_c${c} $n $R/configs/p${p}_c${c}.json; done
  done
done
$PY -m emergency_sim frequencies --country PRI --operators 1000 --hour 14 --duration-hours 6 \
    --out $R > /dev/null
$PY tools/interference_tables.py $R | tee $R/tables.md
