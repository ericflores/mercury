#!/bin/sh
# How a gateway times its answer to a knock (utils/access_pool_sim.py): the
# delay by how well it heard the knock (--answer-min at 20 dB to --answer-max
# at -12 dB), a random pause on top (--jitter), and the time a gateway needs
# to notice that another has started to answer (--sense-s, assumed 0.3 s).
# The client listens through the whole answer window before it knocks again
# (--listen).
# One calling channel against four sub-channels.  40 seeds of 6 hours a row.
# From the repository root:
#   sh docs/connection-audit-results/access/run-answer.sh > answer-results.txt
set -eu
A="python3 utils/access_pool_sim.py --hours 6 --seeds 40 --order short --fresh --no-listing --backoff-max 180 --sense-s 0.3 --listen"
{
for n in 24 40 64; do
    echo "$A --scheme home --home best --clients $n"
    # no order by strength: every gateway answers at once, or after a random pause only
    echo "$A --clients $n --answer-max 0.3"
    echo "$A --clients $n --answer-max 0.3 --jitter 3"
    for am in 2.3 5 10; do
        for j in 0 1 3; do
            echo "$A --clients $n --answer-max $am --jitter $j"
        done
    done
    echo "$A --clients $n --answer-max 20 --jitter 3"
    echo "$A --clients $n --answer-max 40 --jitter 3"
    echo "$A --clients $n --defer 90"
    echo "$A --clients $n --defer 90 --answer-max 5 --jitter 1"
    # one calling channel, the 1 kHz knock
    echo "$A --clients $n --subs 1 --knock-s 0.8"
    echo "$A --clients $n --subs 1 --knock-s 0.8 --answer-max 5 --jitter 1"
    echo "$A --clients $n --subs 1 --knock-s 0.8 --answer-max 5 --jitter 1 --defer 90"
done
# gateways that never, or always, hear each other
for gg in 0 1; do
    for n in 24 40; do
        echo "$A --clients $n --gg $gg"
        echo "$A --clients $n --gg $gg --answer-max 5 --jitter 1"
        echo "$A --clients $n --gg $gg --answer-max 10 --jitter 3"
    done
done
# a gateway whose grant went unanswered waits for the next knock and adds a
# random pause that grows with each failure
for gg in 0 0.5 1; do
    for n in 24 40; do
        echo "$A --clients $n --gg $gg --answer-max 10 --jitter 3 --retry-pause 6"
    done
done
echo "$A --clients 64 --answer-max 10 --jitter 3 --retry-pause 6"
# eight gateways: twice the traffic on the calling frequency
for n in 80 128; do
    echo "$A --gateways 8 --clients $n --answer-max 5 --jitter 1"
    echo "$A --gateways 8 --clients $n --answer-max 5 --jitter 1 --subs 1 --knock-s 0.8"
done
} | xargs -P "${JOBS:-4}" -I{} sh -c '{}' | sort
