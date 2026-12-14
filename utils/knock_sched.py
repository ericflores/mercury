#!/usr/bin/env python3
"""knock_sched.py -- a caller's knock train against a scanning gateway: how
often, and how soon, a whole knock falls inside the gateway's listening
window.  Pure geometry (docs/improvements/36-scanning-gateways.md, "Phase 1
as designed"): nothing here decodes a signal.

The gateway scans N channels, staying D seconds on each, deaf for the first
0.5 s of every stay while the host retunes; it is on the caller's channel in
one window of every cycle T = N * D, at a phase the caller does not know.
The caller sends knocks of K = 0.8 s (20 symbols of 40 ms), each followed by
a listening gap of `gap` seconds plus a random 0..`jit` s, in series of `nk`
knocks, with a random pause between series, up to three series.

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

Fixed seeds: the output is reproducible.  20,000 trials a line.
"""
import math
import random
import statistics

K = 0.80            # knock length, 20 symbols of 40 ms
DEAF = 0.5          # deaf start of each stay (the scanning host retunes)
REPLY_DELAY = 0.3   # gateway decision + PTT + audio latency (assumed)
REPLY = 0.80        # reply length


def run(N, D, gap, jit, nk, pause, hold, m, nseries=3, trials=20000, seed=1):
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
            times.append(hit[1] + K + REPLY_DELAY + REPLY)
    cum = []
    c = 0
    for k in range(nseries):
        c += held[k]
        cum.append(c / trials)

    def q(a, p):
        return sorted(a)[int(p * (len(a) - 1))] if a else float('nan')
    return cum, (statistics.mean(times) if times else float('nan')), q(times, 0.95)


def line(tag, N, D, gap, jit, nk, pause, hold, m):
    cum, mean, p95 = run(N, D, gap, jit, nk, pause, hold, m)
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


if __name__ == '__main__':
    main()
