#!/bin/sh
# Regenerates everything under results/.  From utils/emergency_sim:
#   sh tools/run_results.sh            (about 15 minutes on 4 cores)
# Seeds are fixed, so the output is reproducible byte for byte (the "seconds"
# field of each JSON is the one exception: wall time).
#
# Two gateway choice rules (no data says how real operators choose):
#   results/            the default, choice_rule = weighted_all
#   results/top_k/      the pessimistic case, choice_rule = top_k, top_k = 3
set -eu
PY=${PY:-.venv/bin/python}
J=${JOBS:-4}
R=results
RK=$R/top_k
rm -rf $R/sensitivity $R/configs $RK
mkdir -p $R/sensitivity $R/configs $RK/sensitivity

# Config files: the default rule needs none (it is the default); the other rule
# and the sensitivity cells are explicit.
echo '{"choice_rule": "weighted_all"}' > $R/configs/rule_weighted_all.json
echo '{"choice_rule": "top_k", "top_k": 3}' > $R/configs/rule_top_k.json

# Coverage of every country of the demand table (independent of the rule).
$PY -m emergency_sim coverage --out $R

# Sweeps of 200 runs: highest coverage (GBR), lowest non-zero coverage (ARE),
# a large-demand middle case (JPN), and a zero-data case (CYP).  Start hour
# is random per run (seeded).  Then 200 draws of a random country and hour.
# First the default rule, then the same seeds with top_k.
for c in GBR ARE JPN CYP; do
  $PY -m emergency_sim sweep --country $c --runs 200 --jobs $J --out $R
  $PY -m emergency_sim sweep --country $c --runs 200 --jobs $J \
      --config $R/configs/rule_top_k.json --out $RK
done
$PY -m emergency_sim sweep --random --draws 200 --jobs $J --out $R
$PY -m emergency_sim sweep --random --draws 200 --jobs $J \
    --config $R/configs/rule_top_k.json --out $RK

# Sensitivity, one country (JPN), 100 paired runs a cell (same seeds, so the
# same start hours in every cell).  Default rule -> results/sensitivity; the
# same grid under top_k -> results/top_k/sensitivity.
for po in 7 17 27; do
  for bg in 0 0.3 0.6; do
    echo "{\"power_offset_db\": $po, \"background_load\": $bg}" > $R/configs/po${po}_bg${bg}.json
    $PY -m emergency_sim sweep --country JPN --runs 100 --jobs $J \
        --config $R/configs/po${po}_bg${bg}.json --out $R/sensitivity --tag po${po}_bg${bg}
    echo "{\"choice_rule\": \"top_k\", \"power_offset_db\": $po, \"background_load\": $bg}" > $R/configs/topk_po${po}_bg${bg}.json
    $PY -m emergency_sim sweep --country JPN --runs 100 --jobs $J \
        --config $R/configs/topk_po${po}_bg${bg}.json --out $RK/sensitivity --tag topk_po${po}_bg${bg}
  done
done
# Rate-model sensitivity: long-transfer rates instead of the session's (default rule).
echo '{"rate_model": "bulk"}' > $R/configs/rate_bulk.json
$PY -m emergency_sim sweep --country JPN --runs 100 --jobs $J \
    --config $R/configs/rate_bulk.json --out $R/sensitivity --tag rate_bulk
