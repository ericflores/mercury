#!/bin/sh
# The access model's grid behind docs/improvements/CONNECTION-AUDIT-AND-PLAN.md
# and 40-coordinated-access.md: one line per cell, 10 seeds of 6 hours each.
# Run from the repository root:  sh docs/connection-audit-results/access/run.sh > results.txt
set -eu
A="python3 utils/access_sim.py --hours 6 --seeds 10"
# load: stations that do not hear each other (hear 0.2), 2 messages an hour each, 10 % priority
for n in 4 8 16 32; do
    $A --mode blind --stations $n
    $A --mode queue --stations $n --renew 170
    $A --mode coord --stations $n
done
# stations that mostly hear each other
for n in 8 16; do
    $A --mode blind --stations $n --hear 0.8
    $A --mode coord --stations $n --hear 0.8
done
# half the messages short enough for one frame
for n in 8 16 32; do
    $A --mode blind --stations $n --flash 0.5
    $A --mode coord --stations $n --flash 0.5
done
# a mixed fleet: a share of the stations calls as today
for l in 0.1 0.3 0.6 1.0; do
    $A --mode coord --stations 16 --legacy $l --renew 170
done
# a gateway-only change against today's callers, without the repeated ACCEPT
$A --mode queue --stations 16
# sensitivity of the coordinated scheme to what was not measured
$A --mode coord --stations 16 --knock-hurt 0.5
$A --mode coord --stations 16 --subbands 1
$A --mode coord --stations 16 --subbands 4
$A --mode coord --stations 16 --slots 2
$A --mode coord --stations 16 --qmax 4
$A --mode coord --stations 16 --qmax 16
# more priority traffic
$A --mode blind --stations 16 --prio 0.3
$A --mode coord --stations 16 --prio 0.3
