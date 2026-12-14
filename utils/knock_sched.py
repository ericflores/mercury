#!/usr/bin/env python3
"""knock_sched.py -- a caller's knock train against a scanning gateway: how
often, and how soon, a whole knock falls inside the gateway's listening
window.  Pure geometry (docs/improvements/36-scanning-gateways.md, "Phase 1
as designed"): nothing here decodes a signal.

The gateway scans N channels, staying D seconds on each, deaf for the first
0.5 s of every stay while the host retunes; it is on the caller's channel in
one window of every cycle T = N * D, at a phase the caller does not know.
The caller sends knocks of K seconds (0.8 s: the MFSK knock, 20 symbols of
40 ms; 0.352 s: the fast knock, the control mode's preamble, two modem frames
and a pilot row), each followed by a listening gap of `gap` seconds plus a
random 0..`jit` s, in series of `nk` knocks, with a random pause between
series, up to three series.

A knock is heard when it lies wholly inside the listening window and the
hold can be raised in time: the decision comes at the end of the knock
(`hold = 'end'`) or `hold` seconds into it (an early decision on the first 12
symbols: 0.5), and the host must still hear PENDING `m` seconds before the
window closes.  Detection is taken as perfect inside that condition; the
detection curves are measured separately.  The reply (0.8 s after
REPLY_DELAY = 0.3 s of gateway decision and PTT, assumed) is counted to give
the time to an answer.

  python3 utils/knock_sched.py            # the tables of the findings
  python3 utils/knock_sched.py > docs/connection-audit-results/knock/sched_results.txt

Sections A to E are the MFSK knock as first scheduled (gap 1.4 s).  F and G
use the gap the project's measured guards give (datalink_arq/arq_protocol.h,
modem/modem.c): the answering station keys ARQ_CHANNEL_GUARD_MS = 700 ms
after it decodes, 100 ms of head silence go before any audio, and the caller
keys again once the reply's start would have been detected (the control
mode's preamble and one frame, 0.3 s; the pattern's first 12 symbols, 0.5 s)
and a round trip of 0.13 s has passed: 1.5 s after a fast knock, 1.7 s after
an MFSK one.  There a series has int(cycle / mean period) + 2 knocks.
Section H is the fast knock of a caller that says its radio is back in
receive fast (the knock's turnaround bit): the gateway keys 350 ms after it
decodes, not 700 ms, and the gap is 1.1 s.  The 350 ms is a placeholder, to
be set by measurement on radios.

Fixed seeds: the output is reproducible.  20,000 trials a line.
"""
import math
import random
import statistics

K = 0.80            # the MFSK knock, 20 symbols of 40 ms
K_FAST = 0.352      # the fast knock: preamble 0.11, two frames 0.22, a pilot row 0.022
DEAF = 0.5          # deaf start of each stay (the scanning host retunes)
REPLY_DELAY = 0.3   # gateway decision + PTT + audio latency (assumed; sections A to E)
REPLY = 0.80        # reply length
REPLY_DELAY_GUARDS = 0.85   # decode 0.05, ARQ_CHANNEL_GUARD_MS 0.7, head silence 0.1 (F, G)
REPLY_DELAY_FAST = 0.50     # decode 0.05, a guard of 0.35 (placeholder), head silence 0.1 (H)


def run(N, D, gap, jit, nk, pause, hold, m, nseries=3, trials=20000, seed=1, K=K,
        reply_delay=REPLY_DELAY, reply=REPLY):
    rnd = random.Random(seed)
    T = N * D
    held = [0] * nseries      # first hold in series k
    times = []                # time from the first knock to the end of the reply
    for _ in range(trials):
        phi = rnd.uniform(0, T)
        t = 0.0
        hit = None
        for k in range(nseries):
            for _i in range(nk):
                s = t
                j = math.floor((s - phi - DEAF) / T)
                ls = phi + j * T + DEAF
                le = phi + j * T + D
                need = K if hold == 'end' else hold
                if s >= ls and s + need <= le - m:
                    hit = (k, s)
                    break
                t = s + K + gap + rnd.uniform(0, jit)
            if hit:
                break
            t += rnd.uniform(*pause)
        if hit:
            held[hit[0]] += 1
            times.append(hit[1] + K + reply_delay + reply)
    cum = []
    c = 0
    for k in range(nseries):
        c += held[k]
        cum.append(c / trials)

    def q(a, p):
        return sorted(a)[int(p * (len(a) - 1))] if a else float('nan')
    return cum, (statistics.mean(times) if times else float('nan')), q(times, 0.95)


def line(tag, N, D, gap, jit, nk, pause, hold, m, K=K, reply_delay=REPLY_DELAY, reply=REPLY):
    cum, mean, p95 = run(N, D, gap, jit, nk, pause, hold, m, K=K,
                         reply_delay=reply_delay, reply=reply)
    print(f"{tag:14s} N={N} D={D:<3} gap={gap}+U(0,{jit}) n={nk:<2} pause={pause} "
          f"hold={hold} m={m} | series1 {cum[0] * 100:5.1f}%  2 {cum[1] * 100:5.1f}%  "
          f"3 {cum[2] * 100:5.1f}% | mean {mean:5.1f}s p95 {p95:5.1f}s")


def main():
    pause_new = (0.8, 1.4)
    print("# A: proposed schedule (gap 1.4+U(0,0.3), 10 knocks, pause 0.8-1.4), hold at the end of the knock, margin 0.3")
    for D in (4, 3, 2, 1.5):
        for N in (2, 4, 6):
            line("proposed", N, D, 1.4, 0.3, 10, pause_new, 'end', 0.3)
    print("# B: gap and jitter alternatives (N=4)")
    for D in (4, 3):
        for gap, jit in ((1.2, 0.0), (1.4, 0.3), (2.0, 0.5)):
            line("gap", 4, D, gap, jit, 10, pause_new, 'end', 0.3)
    print("# C: pause between series (N=4, D=3, gap 1.4+U(0,0.3))")
    for pause in ((0.0, 1.76), (0.5, 2.0), (0.8, 1.4), (0.0, 0.0)):
        line("pause", 4, 3, 1.4, 0.3, 10, pause, 'end', 0.3)
    print("# D: margin m and early hold (N=4, D=3, proposed schedule)")
    for hold in ('end', 0.5):
        for m in (0.0, 0.3, 0.5):
            line("hold/margin", 4, 3, 1.4, 0.3, 10, pause_new, hold, m)
    print("# E: series length (D=4, proposed schedule)")
    for N in (4, 6, 8):
        for nk in (6, 8, 10, 14):
            line("series length", N, 4, 1.4, 0.3, nk, pause_new, 'end', 0.3)

    def cycle_series(N, D, K, gap, jit):
        return int(N * D / (K + gap + jit / 2)) + 2

    print("# F: the fast knock (K=0.352, gap 1.5+U(0,0.3), a series covers the cycle), margin 0.3")
    for hold in ('end', 0.25):
        for D in (4, 3, 2, 1.5):
            for N in (2, 4, 6):
                nk = cycle_series(N, D, K_FAST, 1.5, 0.3)
                line("fast", N, D, 1.5, 0.3, nk, pause_new, hold, 0.3, K=K_FAST,
                     reply_delay=REPLY_DELAY_GUARDS, reply=K_FAST)
    print("# G: the MFSK knock with the measured guards (K=0.8, gap 1.7+U(0,0.3), hold 0.5 s in), margin 0.3")
    for D in (4, 3, 2, 1.5):
        for N in (2, 4, 6):
            nk = cycle_series(N, D, K, 1.7, 0.3)
            line("mfsk guards", N, D, 1.7, 0.3, nk, pause_new, 0.5, 0.3,
                 reply_delay=REPLY_DELAY_GUARDS)
    print("# H: the fast knock, turnaround bit set (K=0.352, gap 1.1+U(0,0.3), guard 0.35 s), hold at the end, margin 0.3")
    for D in (4, 3, 2, 1.5):
        for N in (2, 4, 6):
            nk = cycle_series(N, D, K_FAST, 1.1, 0.3)
            line("fast turn", N, D, 1.1, 0.3, nk, pause_new, 'end', 0.3, K=K_FAST,
                 reply_delay=REPLY_DELAY_FAST, reply=K_FAST)


if __name__ == '__main__':
    main()
