#!/usr/bin/env python3
"""Summary of ab.sh output: sess_summ.py sessions_off.txt sessions_on.txt"""
import re, statistics as st, sys

def load(p):
    d = {}
    for l in open(p):
        m = re.search(r'seed=(\d+) rc=(\d+) test=([\d.]+)s .*datac16_ok=(\d+) datac16_fail=(\d+) kb_recovered=(\d+) chain_recovered=(\d+)', l)
        if not m: continue
        seed, rc, t, ok, bad, kb, ch = m.groups()
        passed = ' ok ' in l or '\tmercuryintegration' in l and not l.split('late_or_ringfull=')[1].startswith('0 FAIL')
        d[int(seed)] = dict(rc=int(rc), t=float(t), ok=int(ok), bad=int(bad), kb=int(kb), ch=int(ch), passed=int(rc) == 0 and 'FAIL' not in l)
    return d

off, on = load(sys.argv[1]), load(sys.argv[2])
seeds = sorted(set(off) & set(on))
def tot(d, k): return sum(d[s][k] for s in seeds)
def line(name, d):
    ts = [d[s]['t'] for s in seeds]
    print('%s: %d sessions, completed %d, time mean %.0f s, median %.0f s, min-max %.0f-%.0f; DATAC16 packets decoded %d, failed %d; known-bits recoveries %d, chain (nothing known) recoveries %d' % (
        name, len(seeds), sum(d[s]['passed'] for s in seeds), st.mean(ts), st.median(ts), min(ts), max(ts), tot(d, 'ok'), tot(d, 'bad'), tot(d, 'kb'), tot(d, 'ch')))
line('off (known bits)', off)
line('on  (+ chain)   ', on)
dt = [on[s]['t'] - off[s]['t'] for s in seeds]
print('paired time difference on - off: mean %.1f s, median %.1f s; on faster in %d of %d, slower in %d' % (st.mean(dt), st.median(dt), sum(x < 0 for x in dt), len(dt), sum(x > 0 for x in dt)))
print('seeds where the frame counts differ (sessions are not deterministic, pitfall 19):', sum((off[s]['ok'], off[s]['bad']) != (on[s]['ok'], on[s]['bad']) for s in seeds))
