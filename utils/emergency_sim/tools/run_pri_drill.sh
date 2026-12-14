#!/bin/sh
# Hypothetical drill for Puerto Rico (PRI): N operators (N is an assumption, not
# a count of any real event), one message each, first messages uniform in the
# first 2 h, 6 h simulated, start 14:00 UTC, 200 runs (seeds 1..200), default
# rule and top_k.  From utils/emergency_sim:  sh tools/run_pri_drill.sh
# Writes results/pri_drill/ (git-ignored).
set -eu
PY=${PY:-.venv/bin/python}
J=${JOBS:-4}
R=results/pri_drill
mkdir -p $R/configs
echo '{"choice_rule": "top_k", "top_k": 3}' > $R/configs/rule_top_k.json
for n in 50 200 1000 5000; do
  $PY -m emergency_sim sweep --country PRI --operators $n --messages-per-operator 1 \
      --window-hours 2 --duration-hours 6 --hour 14 --runs 200 --jobs $J --out $R > /dev/null
  $PY -m emergency_sim sweep --country PRI --operators $n --messages-per-operator 1 \
      --window-hours 2 --duration-hours 6 --hour 14 --runs 200 --jobs $J \
      --config $R/configs/rule_top_k.json --out $R/top_k > /dev/null
done
