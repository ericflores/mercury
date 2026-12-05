#!/bin/sh
# Regenerates everything under results/.  From utils/emergency_sim:
#   sh tools/run_results.sh            (about 15 minutes on 4 cores)
# Seeds are fixed, so the output is reproducible byte for byte.
set -eu
PY=${PY:-.venv/bin/python}
J=${JOBS:-4}
R=results
mkdir -p $R/sensitivity $R/configs

# Coverage of every country of the demand table (default config).
$PY -m emergency_sim coverage --out $R

# Sweeps of 200 runs: highest coverage (GBR), lowest non-zero coverage (ARE),
# a large-demand middle case (JPN), and a zero-data case (CYP).  Start hour
# is random per run (seeded).
for c in GBR ARE JPN CYP; do
  $PY -m emergency_sim sweep --country $c --runs 200 --jobs $J --out $R
done
# 200 draws of a random country and start hour.
$PY -m emergency_sim sweep --random --draws 200 --jobs $J --out $R

# Sensitivity, one country (JPN), 100 paired runs a cell (same seeds, so the
# same start hours in every cell).
for po in 7 17 27; do
  for bg in 0 0.3 0.6; do
    echo "{\"power_offset_db\": $po, \"background_load\": $bg}" > $R/configs/po${po}_bg${bg}.json
    $PY -m emergency_sim sweep --country JPN --runs 100 --jobs $J \
        --config $R/configs/po${po}_bg${bg}.json --out $R/sensitivity --tag po${po}_bg${bg}
  done
done
# Sensitivity to the choice rule (top_k of the task is 3).
for k in 10 30 1000; do
  echo "{\"top_k\": $k}" > $R/configs/topk${k}.json
  $PY -m emergency_sim sweep --country JPN --runs 100 --jobs $J \
      --config $R/configs/topk${k}.json --out $R/sensitivity --tag topk${k}
done
echo '{"top_k_unit": "links"}' > $R/configs/topk3_links.json
$PY -m emergency_sim sweep --country JPN --runs 100 --jobs $J \
    --config $R/configs/topk3_links.json --out $R/sensitivity --tag topk3_links
# Rate-model sensitivity: long-transfer rates instead of the session's.
echo '{"rate_model": "bulk"}' > $R/configs/rate_bulk.json
$PY -m emergency_sim sweep --country JPN --runs 100 --jobs $J \
    --config $R/configs/rate_bulk.json --out $R/sensitivity --tag rate_bulk
# The same grid with top_k = 1000 (every ranked station is a candidate): the
# regime in which the supply, not the choice rule, limits the count.  60 runs.
for po in 7 17 27; do
  for bg in 0 0.3 0.6; do
    echo "{\"power_offset_db\": $po, \"background_load\": $bg, \"top_k\": 1000}" > $R/configs/k1000_po${po}_bg${bg}.json
    $PY -m emergency_sim sweep --country JPN --runs 60 --jobs $J \
        --config $R/configs/k1000_po${po}_bg${bg}.json --out $R/sensitivity --tag k1000_po${po}_bg${bg}
  done
done
