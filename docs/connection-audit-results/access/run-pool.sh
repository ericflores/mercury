#!/bin/sh
# The grid of utils/access_pool_sim.py behind proposal 40 and the audit's
# section 9.7: four gateways, a calling frequency shared (pool) or one each
# (home).  10 seeds of 6 hours a row.  From the repository root:
#   sh docs/connection-audit-results/access/run-pool.sh > pool-results.txt
set -eu
A="python3 utils/access_pool_sim.py --hours 6 --seeds 10 --order short --fresh --no-listing --backoff-max 180"
for n in 24 40 64; do
    $A --scheme home --home best --clients $n
    $A --scheme home --home any --clients $n
    $A --scheme pool --clients $n
    $A --scheme pool --clients $n --defer 90
done
# how many gateways a client reaches
for r in 0 0.3 1.0; do
    $A --scheme home --home best --clients 64 --reach $r
    $A --scheme home --home any --clients 64 --reach $r
    $A --scheme pool --clients 64 --reach $r
    $A --scheme pool --clients 64 --reach $r --defer 90
done
# sensitivity of the shared calling frequency
$A --scheme pool --clients 64 --subs 1 --knock-s 0.8
$A --scheme pool --clients 64 --gg 0
$A --scheme pool --clients 64 --gg 1
$A --scheme pool --clients 64 --collect 0
$A --scheme pool --clients 64 --collect 8
python3 utils/access_pool_sim.py --hours 6 --seeds 10 --order short --fresh --backoff-max 180 --scheme pool --clients 64
python3 utils/access_pool_sim.py --hours 6 --seeds 10 --order age --fresh --no-listing --backoff-max 180 --scheme pool --clients 64
python3 utils/access_pool_sim.py --hours 6 --seeds 10 --order age --fresh --no-listing --backoff-max 180 --scheme home --clients 64
python3 utils/access_pool_sim.py --hours 6 --seeds 10 --order short --fresh --no-listing --backoff-max 60 --scheme pool --clients 64
# today's blind calls, the clients of one gateway (one of four)
python3 utils/access_sim.py --hours 6 --seeds 10 --mode blind --stations 6
python3 utils/access_sim.py --hours 6 --seeds 10 --mode blind --stations 10
python3 utils/access_sim.py --hours 6 --seeds 10 --mode blind --stations 16
